#include "wayland.h"
#include "../player/reader.h"
#include <QGuiApplication>
#include <algorithm>
#include <cstring>

double monotonicNow() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return double(t.tv_sec) + double(t.tv_nsec) * 1e-9; }

namespace {
struct Found { Way* w; bool parametric = false, tf = false, primaries = false, perceptual = false; };

const wp_presentation_listener kPresentation = {[](void* u, wp_presentation*, uint32_t id) { static_cast<Found*>(u)->w->monotonic = id == CLOCK_MONOTONIC; }};
const wp_color_manager_v1_listener kColours = {
  [](void* u, wp_color_manager_v1*, uint32_t i) { if (i == WP_COLOR_MANAGER_V1_RENDER_INTENT_PERCEPTUAL) static_cast<Found*>(u)->perceptual = true; },
  [](void* u, wp_color_manager_v1*, uint32_t f) { auto* x = static_cast<Found*>(u); if (f == WP_COLOR_MANAGER_V1_FEATURE_PARAMETRIC) x->parametric = true; if (f == WP_COLOR_MANAGER_V1_FEATURE_SET_MASTERING_DISPLAY_PRIMARIES) x->w->mastering = true; },
  [](void* u, wp_color_manager_v1*, uint32_t t) { if (t == WP_COLOR_MANAGER_V1_TRANSFER_FUNCTION_ST2084_PQ) static_cast<Found*>(u)->tf = true; },
  [](void* u, wp_color_manager_v1*, uint32_t p) { if (p == WP_COLOR_MANAGER_V1_PRIMARIES_BT2020) static_cast<Found*>(u)->primaries = true; },
  [](void*, wp_color_manager_v1*) {}};
const wl_registry_listener kRegistry = {
  [](void* u, wl_registry* r, uint32_t name, const char* what, uint32_t version) {
    Way& w = *static_cast<Found*>(u)->w;
    const auto bind = [&](auto*& to, const wl_interface& i, uint32_t v) { if (!to && !strcmp(what, i.name)) to = static_cast<std::decay_t<decltype(to)>>(wl_registry_bind(r, name, &i, std::min(version, v))); };
    bind(w.compositor, wl_compositor_interface, 4); bind(w.subcompositor, wl_subcompositor_interface, 1); bind(w.viewporter, wp_viewporter_interface, 1);
    bind(w.pixels, wp_single_pixel_buffer_manager_v1_interface, 1);
    bind(w.idle, zwp_idle_inhibit_manager_v1_interface, 1);
    if (!w.presentation) { bind(w.presentation, wp_presentation_interface, 1); if (w.presentation) wp_presentation_add_listener(w.presentation, &kPresentation, u); }
    if (!w.colours) { bind(w.colours, wp_color_manager_v1_interface, 1); if (w.colours) wp_color_manager_v1_add_listener(w.colours, &kColours, u); }
  },
  [](void*, wl_registry*, uint32_t) {}};
}

Way* Way::get() {
  static Way* const way = []() -> Way* {
    auto* app = qGuiApp ? qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>() : nullptr;
    if (!app || !app->display()) { playerSay("player: this is not a Wayland session"); return nullptr; }
    auto* w = new Way; w->display = app->display(); w->queue = wl_display_create_queue(w->display);   // for as long as the program runs
    auto* through = static_cast<wl_display*>(wl_proxy_create_wrapper(w->display)); wl_proxy_set_queue(reinterpret_cast<wl_proxy*>(through), w->queue);
    wl_registry* r = wl_display_get_registry(through); wl_proxy_wrapper_destroy(through);
    Found f{w}; wl_registry_add_listener(r, &kRegistry, &f);
    wl_display_roundtrip_queue(w->display, w->queue);   // what there is
    wl_display_roundtrip_queue(w->display, w->queue);   // and what that can do
    wl_registry_destroy(r);
    w->pq = f.parametric && f.tf && f.primaries && f.perceptual;
    if (!w->compositor || !w->subcompositor || !w->viewporter) { playerSay("player: the compositor lacks what the video needs (wl_subcompositor, wp_viewporter)"); return nullptr; }
    playerSay("player: Wayland; times of the screen: %s, HDR pictures: %s", w->monotonic ? "yes" : "no", w->pq ? "taken" : "not taken");
    return w;
  }();
  return way;
}
