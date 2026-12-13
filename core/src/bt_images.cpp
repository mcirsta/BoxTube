#include "bt_images.h"
#include "bt_http.h"
#include <curl/curl.h>
#include <atomic>
#include <map>
#include <mutex>
#include <thread>

namespace {
struct Job {
  uint64_t id = 0;
  std::vector<std::string> urls;
  size_t at = 0;                  // the address being tried
  ImageFetcher::Done done = nullptr;
  void* user = nullptr;
  CURL* easy = nullptr;
  std::string body;
};
size_t onBody(char* p, size_t sz, size_t n, void* u) { ((Job*)u)->body.append(p, sz * n); return sz * n; }
}  // namespace

struct ImageFetcher::Impl {
  std::string caFile;
  CURLM* multi = nullptr;
  std::thread thread;
  std::atomic<bool> stop{false};
  std::mutex mu;                       // the job tables
  std::recursive_mutex callMu;         // held while a callback runs, so cancel can wait for it
  std::map<uint64_t, Job*> jobs;       // every live job
  std::vector<Job*> added;             // started, not yet given to curl
  std::vector<uint64_t> cancelled;     // to take out of curl
  uint64_t next = 1;

  // Points the job's handle at its current address and hands it to curl.
  void begin(Job* j) {
    if (!j->easy) j->easy = curl_easy_init();
    CURL* h = j->easy;
    curl_easy_reset(h);
    j->body.clear();
    curl_easy_setopt(h, CURLOPT_URL, j->urls[j->at].c_str());
    curl_easy_setopt(h, CURLOPT_PROTOCOLS_STR, "https");
    curl_easy_setopt(h, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(h, CURLOPT_REDIR_PROTOCOLS_STR, "https");
    curl_easy_setopt(h, CURLOPT_MAXREDIRS, 3L);
    curl_easy_setopt(h, CURLOPT_CONNECTTIMEOUT, 20L);
    curl_easy_setopt(h, CURLOPT_TIMEOUT, 30L);
    curl_easy_setopt(h, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(h, CURLOPT_HTTP_VERSION, (long)CURL_HTTP_VERSION_2TLS);
    curl_easy_setopt(h, CURLOPT_PIPEWAIT, 1L);   // wait for the open connection rather than open another
    curl_easy_setopt(h, CURLOPT_USERAGENT, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/159.0.0.0 Safari/537.36");
    curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, onBody);
    curl_easy_setopt(h, CURLOPT_WRITEDATA, j);
    curl_easy_setopt(h, CURLOPT_PRIVATE, j);
    std::string err;
    Http::setTrust(h, caFile, err);
    curl_multi_add_handle(multi, h);
  }
  void drop(Job* j) {   // out of curl and the tables, freed
    if (j->easy) { curl_multi_remove_handle(multi, j->easy); curl_easy_cleanup(j->easy); }
    delete j;
  }
  void finish(Job* j, bool ok, const char* error) {
    {
      std::lock_guard<std::recursive_mutex> call(callMu);
      bool live;
      { std::lock_guard<std::mutex> l(mu); live = jobs.erase(j->id) > 0; }
      if (live) j->done(j->user, ok ? 0 : 1, ok ? (const unsigned char*)j->body.data() : nullptr, ok ? j->body.size() : 0, error);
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
        const bool ok = m->data.result == CURLE_OK && code == 200 && !j->body.empty();
        const std::string why = m->data.result != CURLE_OK ? curl_easy_strerror(m->data.result) : "HTTP " + std::to_string(code);
        curl_multi_remove_handle(multi, j->easy);
        if (!ok && j->at + 1 < j->urls.size()) { j->at++; begin(j); continue; }   // that size is missing: the next
        finish(j, ok, ok ? "" : ("picture request: " + why).c_str());
      }
      curl_multi_poll(multi, nullptr, 0, 1000, nullptr);
    }
  }
};

ImageFetcher::ImageFetcher(std::string caFile) : d(new Impl) {
  Http::globalInit();
  d->caFile = std::move(caFile);
  d->multi = curl_multi_init();
  curl_multi_setopt(d->multi, CURLMOPT_PIPELINING, (long)CURLPIPE_MULTIPLEX);
  d->thread = std::thread([this] { d->run(); });
}

ImageFetcher::~ImageFetcher() {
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

uint64_t ImageFetcher::start(std::vector<std::string> urls, Done done, void* user) {
  Job* j = new Job;
  j->urls = std::move(urls); j->done = done; j->user = user;
  {
    std::lock_guard<std::mutex> l(d->mu);
    j->id = d->next++;
    d->jobs[j->id] = j;
    d->added.push_back(j);
  }
  curl_multi_wakeup(d->multi);
  return j->id;
}

void ImageFetcher::cancel(uint64_t handle) {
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
