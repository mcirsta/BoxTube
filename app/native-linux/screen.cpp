#include "screen.h"
#include "wayland.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <map>
#include <unistd.h>

namespace {
struct Answer { bool ready = false, failed = false, done = false; double peak = 0, white = 0, most = 0; };
const wp_image_description_v1_listener kDescription = {
  [](void* u, wp_image_description_v1*, uint32_t, const char*) { static_cast<Answer*>(u)->failed = true; },
  [](void* u, wp_image_description_v1*, uint32_t) { static_cast<Answer*>(u)->ready = true; },
  [](void* u, wp_image_description_v1*, uint32_t, uint32_t) { static_cast<Answer*>(u)->ready = true; }};
const wp_image_description_info_v1_listener kInfo = {
  [](void* u, wp_image_description_info_v1*) { static_cast<Answer*>(u)->done = true; },
  [](void*, wp_image_description_info_v1*, int32_t fd, uint32_t) { close(fd); },
  [](void*, wp_image_description_info_v1*, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t) {},
  [](void*, wp_image_description_info_v1*, uint32_t) {}, [](void*, wp_image_description_info_v1*, uint32_t) {}, [](void*, wp_image_description_info_v1*, uint32_t) {},
  [](void* u, wp_image_description_info_v1*, uint32_t, uint32_t max, uint32_t white) { auto* a = static_cast<Answer*>(u); a->most = max; a->white = white; },
  [](void*, wp_image_description_info_v1*, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t) {},
  [](void* u, wp_image_description_info_v1*, uint32_t, uint32_t max) { static_cast<Answer*>(u)->peak = max; },
  [](void*, wp_image_description_info_v1*, uint32_t) {}, [](void*, wp_image_description_info_v1*, uint32_t) {}};

struct Known { wp_color_management_output_v1* output = nullptr; bool stale = true; ScreenLight light; };
const wp_color_management_output_v1_listener kOutput = {[](void* u, wp_color_management_output_v1*) { static_cast<Known*>(u)->stale = true; }};
}

double testLight() {
  static const double test = [] { const char* e = getenv("BOXTUBE_TEST_SCREEN"); const char* x = e ? strchr(e, 'x') : nullptr; return x ? atof(x + 1) : 0; }();
  return test;
}

ScreenLight lightOf(wp_image_description_v1* d, wl_event_queue* queue) {
  wl_display* display = Way::get()->display; Answer a;
  wp_image_description_v1_add_listener(d, &kDescription, &a);
  while (!a.ready && !a.failed) if (wl_display_dispatch_queue(display, queue) < 0) break;
  if (a.ready) {
    auto* info = wp_image_description_v1_get_information(d); wp_image_description_info_v1_add_listener(info, &kInfo, &a);
    while (!a.done) if (wl_display_dispatch_queue(display, queue) < 0) break;
    wp_image_description_info_v1_destroy(info);
  }
  wp_image_description_v1_destroy(d);
  ScreenLight l; const double peak = a.peak > 0 ? a.peak : a.most;
  if (a.white > 0 && peak > a.white * 1.1) { l.hdr = true; l.peak = l.white * peak / a.white; }
  return l;
}

ScreenLight screenLight(wl_output* output) {
  if (const double t = testLight()) return {t > 1, 203 * t, 203};
  Way* w = Way::get();
  if (!w || !w->colours || !output) return {};
  static wl_event_queue* const queue = wl_display_create_queue(w->display); static std::map<wl_output*, Known> known;
  wl_display_dispatch_queue_pending(w->display, queue);
  Known& k = known[output];
  if (!k.output) {
    auto* m = static_cast<wp_color_manager_v1*>(wl_proxy_create_wrapper(w->colours)); wl_proxy_set_queue(reinterpret_cast<wl_proxy*>(m), queue);
    k.output = wp_color_manager_v1_get_output(m, output); wl_proxy_wrapper_destroy(m);
    wp_color_management_output_v1_add_listener(k.output, &kOutput, &k);
  }
  if (k.stale) { k.stale = false; k.light = lightOf(wp_color_management_output_v1_get_image_description(k.output), queue); }
  return k.light;
}
