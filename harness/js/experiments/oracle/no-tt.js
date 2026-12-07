try { delete window.trustedTypes; } catch (e) {} try { Object.defineProperty(window, "trustedTypes", { value: undefined, configurable: true }); } catch (e) {}
