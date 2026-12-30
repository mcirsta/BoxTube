// How bright a screen can go, as the compositor has it set now.
#pragma once
struct wl_event_queue; struct wl_output; struct wp_image_description_v1;

struct ScreenLight {
  bool hdr = false;                  // it goes brighter than white in ordinary windows
  double peak = 203, white = 203;    // cd/m2, on the scale of an HDR picture, where white is 203 (BT.2408): the compositor puts that where its own white is
};
ScreenLight screenLight(wl_output* output);   // the GUI's thread; cheap, asked anew only when the compositor says it has changed
// What a description says; it is destroyed. Waits for the compositor's answer, on that queue (the description's).
ScreenLight lightOf(wp_image_description_v1* d, wl_event_queue* queue);
// Test hook, as in the app: BOXTUBE_TEST_SCREEN=2160x3.0 takes the screen as an HDR one that goes three times as bright as white. 0: not set
double testLight();
