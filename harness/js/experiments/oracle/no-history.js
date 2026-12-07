try { Object.defineProperty(History.prototype, "length", { get: new Proxy(function length() { return 0; }, {}), configurable: true }); } catch (e) {}
