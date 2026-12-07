try { delete window.chrome; } catch (e) {} try { Object.defineProperty(window, "chrome", { value: undefined, configurable: true, writable: true }); } catch (e) {}
