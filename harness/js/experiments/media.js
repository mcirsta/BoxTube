// experiment: media capability surface
(function (g) {
  function HTMLMediaElement() {} function HTMLVideoElement() {} function HTMLAudioElement() {}
  HTMLMediaElement.prototype.canPlayType = function (t) { __touch("canPlayType(" + t + ")"); return /mp4|m4a|webm|ogg|mpeg|wav|flac|aac/.test(String(t)) ? "maybe" : ""; };
  HTMLVideoElement.prototype = Object.create(HTMLMediaElement.prototype); HTMLAudioElement.prototype = Object.create(HTMLMediaElement.prototype);
  g.HTMLMediaElement = HTMLMediaElement; g.HTMLVideoElement = HTMLVideoElement; g.HTMLAudioElement = HTMLAudioElement;
})(globalThis);
