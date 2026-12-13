#include "bt_net.h"
#include <curl/curl.h>
#include <atomic>
#include <condition_variable>
#include <map>
#include <mutex>
#include <thread>

static const char* PICTURE_UA = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/159.0.0.0 Safari/537.36";

struct Net::Job {
  uint64_t id = 0;
  HttpRequest rq;                       // the request (a picture: its first address)
  std::vector<std::string> urls;        // a picture's addresses, tried in order
  size_t at = 0;
  bool head = false;                    // preconnect: no body, no answer wanted
  std::function<void(HttpResponse&)> done;
  CURL* easy = nullptr;
  curl_slist* headers = nullptr;
  HttpResponse rs;
};

namespace {
size_t onBody(char* p, size_t sz, size_t n, void* u) { ((HttpResponse*)u)->body.append(p, sz * n); return sz * n; }
size_t onHeader(char* p, size_t sz, size_t n, void* u) {
  const size_t len = sz * n;
  if (len > 11 && curl_strnequal(p, "set-cookie:", 11)) {
    std::string v(p + 11, len - 11);
    while (!v.empty() && (v.back() == '\r' || v.back() == '\n' || v.back() == ' ')) v.pop_back();
    size_t i = 0; while (i < v.size() && v[i] == ' ') i++;
    ((HttpResponse*)u)->setCookies.push_back(v.substr(i));
  }
  return len;
}
}  // namespace

struct Net::Impl {
  std::string caFile;
  CURLM* multi = nullptr;
  std::thread thread;
  std::atomic<bool> stop{false};
  std::mutex mu;                       // the tables
  std::recursive_mutex callMu;         // held while a callback runs, so cancel can wait for it
  std::map<uint64_t, Job*> jobs;       // every live request
  std::vector<Job*> added;             // started, not yet given to curl
  std::vector<uint64_t> cancelled;     // to take out of curl
  uint64_t next = 1;

  void begin(Job* j) {   // points the job's handle at its current address and hands it to curl
    if (!j->easy) j->easy = curl_easy_init();
    CURL* h = j->easy;
    curl_easy_reset(h);
    if (j->headers) { curl_slist_free_all(j->headers); j->headers = nullptr; }
    j->rs = HttpResponse();
    const std::string& url = j->urls.empty() ? j->rq.url : j->urls[j->at];
    curl_easy_setopt(h, CURLOPT_URL, url.c_str());
    curl_easy_setopt(h, CURLOPT_PROTOCOLS_STR, "https");
    curl_easy_setopt(h, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(h, CURLOPT_REDIR_PROTOCOLS_STR, "https");
    curl_easy_setopt(h, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(h, CURLOPT_CONNECTTIMEOUT, 20L);
    curl_easy_setopt(h, CURLOPT_TIMEOUT, j->rq.timeoutSec);
    curl_easy_setopt(h, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(h, CURLOPT_HTTP_VERSION, (long)CURL_HTTP_VERSION_2TLS);
    curl_easy_setopt(h, CURLOPT_PIPEWAIT, 1L);   // wait for the open connection rather than open another
    curl_easy_setopt(h, CURLOPT_ACCEPT_ENCODING, "");   // brotli, gzip: YouTube's JSON shrinks about twenty-fold
    curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, onBody);
    curl_easy_setopt(h, CURLOPT_WRITEDATA, &j->rs);
    curl_easy_setopt(h, CURLOPT_HEADERFUNCTION, onHeader);
    curl_easy_setopt(h, CURLOPT_HEADERDATA, &j->rs);
    curl_easy_setopt(h, CURLOPT_PRIVATE, j);
    for (const std::string& x : j->rq.headers) j->headers = curl_slist_append(j->headers, x.c_str());
    j->headers = curl_slist_append(j->headers, "Expect:");
    curl_easy_setopt(h, CURLOPT_HTTPHEADER, j->headers);
    if (j->head) curl_easy_setopt(h, CURLOPT_NOBODY, 1L);
    else if (j->rq.method == "POST") {
      curl_easy_setopt(h, CURLOPT_POST, 1L);
      curl_easy_setopt(h, CURLOPT_POSTFIELDS, j->rq.body.data());
      curl_easy_setopt(h, CURLOPT_POSTFIELDSIZE_LARGE, (curl_off_t)j->rq.body.size());
    }
    std::string err;
    if (!Http::setTrust(h, caFile, err)) { j->rs.err = err; }
    curl_multi_add_handle(multi, h);
  }
  void drop(Job* j) {   // out of curl, freed
    if (j->easy) { curl_multi_remove_handle(multi, j->easy); curl_easy_cleanup(j->easy); }
    if (j->headers) curl_slist_free_all(j->headers);
    delete j;
  }
  void finish(Job* j) {
    {
      std::lock_guard<std::recursive_mutex> call(callMu);
      bool live;
      { std::lock_guard<std::mutex> l(mu); live = jobs.erase(j->id) > 0; }
      if (live && j->done) j->done(j->rs);
    }
    drop(j);
  }
  void run() {
    while (!stop) {
      std::vector<Job*> add; std::vector<uint64_t> gone;
      { std::lock_guard<std::mutex> l(mu); add.swap(added); gone.swap(cancelled); }
      for (uint64_t id : gone) {   // still in curl: find it by its handle's job
        CURL** list = curl_multi_get_handles(multi);
        for (CURL** e = list; e && *e; e++) {
          Job* j = nullptr; curl_easy_getinfo(*e, CURLINFO_PRIVATE, (char**)&j);
          if (j && j->id == id) { drop(j); break; }
        }
        curl_free(list);
      }
      for (Job* j : add) begin(j);
      int running = 0;
      curl_multi_perform(multi, &running);
      CURLMsg* m; int left;
      while ((m = curl_multi_info_read(multi, &left))) {
        if (m->msg != CURLMSG_DONE) continue;
        Job* j = nullptr; curl_easy_getinfo(m->easy_handle, CURLINFO_PRIVATE, (char**)&j);
        long code = 0; curl_easy_getinfo(m->easy_handle, CURLINFO_RESPONSE_CODE, &code);
        j->rs.status = (int)code;
        if (m->data.result != CURLE_OK && j->rs.err.empty()) j->rs.err = curl_easy_strerror(m->data.result);
        curl_multi_remove_handle(multi, j->easy);
        const bool ok = j->rs.err.empty() && code == 200 && !j->rs.body.empty();
        if (!j->urls.empty() && !ok && j->at + 1 < j->urls.size()) { j->at++; begin(j); continue; }   // that size is missing: the next
        finish(j);
      }
      curl_multi_poll(multi, nullptr, 0, 1000, nullptr);
    }
  }
};

Net::Net(std::string caFile) : d(new Impl) {
  Http::globalInit();
  d->caFile = std::move(caFile);
  d->multi = curl_multi_init();
  curl_multi_setopt(d->multi, CURLMOPT_PIPELINING, (long)CURLPIPE_MULTIPLEX);
  d->thread = std::thread([this] { d->run(); });
}

Net::~Net() {
  d->stop = true;
  curl_multi_wakeup(d->multi);
  d->thread.join();
  CURL** list = curl_multi_get_handles(d->multi);
  for (CURL** e = list; e && *e; e++) { Job* j = nullptr; curl_easy_getinfo(*e, CURLINFO_PRIVATE, (char**)&j); if (j) d->drop(j); }
  curl_free(list);
  for (Job* j : d->added) d->drop(j);
  curl_multi_cleanup(d->multi);
  delete d;
}

uint64_t Net::start(Job* j) {
  {
    std::lock_guard<std::mutex> l(d->mu);
    j->id = d->next++;
    d->jobs[j->id] = j;
    d->added.push_back(j);
  }
  curl_multi_wakeup(d->multi);
  return j->id;
}

bool Net::perform(const HttpRequest& rq, HttpResponse& rs) {
  struct Wait { std::mutex mu; std::condition_variable cv; bool done = false; HttpResponse rs; };
  auto w = std::make_shared<Wait>();
  Job* j = new Job;
  j->rq = rq;
  j->done = [w](HttpResponse& r) { std::lock_guard<std::mutex> l(w->mu); w->rs = std::move(r); w->done = true; w->cv.notify_all(); };
  start(j);
  std::unique_lock<std::mutex> l(w->mu);
  w->cv.wait(l, [&] { return w->done; });
  rs = std::move(w->rs);
  return rs.err.empty();
}

uint64_t Net::picture(std::vector<std::string> urls, Done done, void* user) {
  Job* j = new Job;
  j->urls = std::move(urls);
  j->rq.timeoutSec = 30;
  j->rq.headers = {std::string("user-agent: ") + PICTURE_UA};
  j->done = [done, user](HttpResponse& r) {
    const bool ok = r.err.empty() && r.status == 200 && !r.body.empty();
    const std::string why = "picture request: " + (r.err.empty() ? "HTTP " + std::to_string(r.status) : r.err);
    done(user, ok ? 0 : 1, ok ? (const unsigned char*)r.body.data() : nullptr, ok ? r.body.size() : 0, ok ? "" : why.c_str());
  };
  return start(j);
}

void Net::preconnect(const std::vector<std::string>& urls) {
  for (const std::string& u : urls) {
    Job* j = new Job;
    j->rq.url = u; j->rq.timeoutSec = 20; j->head = true;
    j->rq.headers = {std::string("user-agent: ") + PICTURE_UA};
    start(j);
  }
}

void Net::cancel(uint64_t handle) {
  std::lock_guard<std::recursive_mutex> call(d->callMu);   // a callback running now finishes first
  std::lock_guard<std::mutex> l(d->mu);
  auto it = d->jobs.find(handle);
  if (it == d->jobs.end()) return;   // done already
  Job* j = it->second;
  d->jobs.erase(it);
  for (auto a = d->added.begin(); a != d->added.end(); ++a) if (*a == j) { d->added.erase(a); delete j; return; }   // never started
  d->cancelled.push_back(handle);
  curl_multi_wakeup(d->multi);
}
