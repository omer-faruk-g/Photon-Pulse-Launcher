// limits.js — basit jeton kovası hız sınırları (bellekte; süreç yeniden başlarsa sıfırlanır).
'use strict';

class RateLimiter {
  // rate: pencere başına izin, windowMs: pencere süresi
  constructor(rate, windowMs) {
    this.rate = rate;
    this.windowMs = windowMs;
    this.buckets = new Map();
  }
  take(key, now = Date.now()) {
    let b = this.buckets.get(key);
    if (!b) {
      b = { tokens: this.rate, at: now };
      this.buckets.set(key, b);
    }
    b.tokens = Math.min(this.rate, b.tokens + ((now - b.at) / this.windowMs) * this.rate);
    b.at = now;
    if (b.tokens < 1) return false;
    b.tokens -= 1;
    return true;
  }
  sweep(now = Date.now()) {
    for (const [k, b] of this.buckets) if (now - b.at > this.windowMs) this.buckets.delete(k);
  }
}

module.exports = { RateLimiter };
