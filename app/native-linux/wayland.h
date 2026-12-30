// What the player asks of the compositor, on Qt's own connection but with event queues of its own, so that neither waits
// for the other. BoxTube on Linux is a Wayland program: there is no X11 part.
#pragma once
#include <ctime>
#include <wayland-client.h>
#include "color-management-v1-client-protocol.h"
#include "idle-inhibit-unstable-v1-client-protocol.h"
#include "presentation-time-client-protocol.h"
#include "single-pixel-buffer-v1-client-protocol.h"
#include "viewporter-client-protocol.h"

struct Way {
  wl_display* display = nullptr; wl_event_queue* queue = nullptr;
  wl_compositor* compositor = nullptr; wl_subcompositor* subcompositor = nullptr; wp_viewporter* viewporter = nullptr;
  wp_single_pixel_buffer_manager_v1* pixels = nullptr;   // may be missing, as the three below
  zwp_idle_inhibit_manager_v1* idle = nullptr;             // keeps the screen on
  wp_presentation* presentation = nullptr; bool monotonic = false;   // its times are of our clock
  wp_color_manager_v1* colours = nullptr; bool pq = false, mastering = false;   // pq: takes HDR pictures; mastering: and how bright they get
  static Way* get();   // null, the reason logged, if this is not Wayland or it lacks what the player needs. First from the GUI's thread
};
double monotonicNow();   // seconds; the clock of the compositor's and PipeWire's times too
