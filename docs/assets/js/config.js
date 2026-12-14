/* Site settings. Edit this file only; pages read it at load time. */
window.PPL_CONFIG = {
  version: "6.4.0",
  repo: "omer-faruk-g/Photon-Pulse-Launcher",

  // URL of the Cloudflare Worker in bridge/ (for example "https://ppl-build.<account>.workers.dev").
  // Empty = the live build button shows "Coming soon" and points to the build-from-source guide.
  bridgeUrl: "https://ppl-build.ppl-build-bridge.workers.dev",

  // Cloudflare Turnstile site key (public). Empty = no bot check on the page (the worker still requires one if
  // its TURNSTILE_SECRET is set).
  turnstileSiteKey: "",

  // Ad slots stay hidden until this is true. Open any page with ?ads=preview to see the empty frames.
  ads: true
};
