// Experiment: give the page a Notification interface and a permissions.query() that answers, as a real background
// tab of a logged-out Chrome does: Notification.permission "default", permissions.query({name:"notifications"}) ->
// PermissionStatus{state:"prompt"}. Without Notification the program never reaches permissions.query (op trace).
(function (g) {
  var nat = g.__bt_native || function (f) { return f; };
  function Notification() {
    if (!(this instanceof Notification)) throw new TypeError("Failed to construct 'Notification': Please use the 'new' operator, this DOM object constructor cannot be called as a function.");
    throw new TypeError("Failed to construct 'Notification': 1 argument required, but only 0 present.");
  }
  nat(Notification, "Notification");
  Object.defineProperty(Notification, "permission", { get: nat(function () { return "default"; }, "get permission"), enumerable: true, configurable: true });
  Object.defineProperty(Notification, "maxActions", { get: nat(function () { return 2; }, "get maxActions"), enumerable: true, configurable: true });
  Object.defineProperty(Notification, "requestPermission", { value: nat(function requestPermission() { return Promise.resolve("default"); }, "requestPermission"), writable: true, enumerable: true, configurable: true });
  Object.defineProperty(Notification.prototype, Symbol.toStringTag, { value: "Notification", configurable: true });
  Object.defineProperty(g, "Notification", { value: Notification, writable: true, configurable: true, enumerable: false });

  function PermissionStatus() { throw new TypeError("Illegal constructor"); }
  nat(PermissionStatus, "PermissionStatus");
  Object.defineProperty(PermissionStatus.prototype, Symbol.toStringTag, { value: "PermissionStatus", configurable: true });
  Object.defineProperty(g, "PermissionStatus", { value: PermissionStatus, writable: true, configurable: true, enumerable: false });
  var perms = g.navigator && g.navigator.permissions, proto = perms && Object.getPrototypeOf(perms);
  if (proto) proto.query = nat(function query(d) {
    if (typeof g.__touch === "function") g.__touch("permissions.query " + (d && d.name));
    if (this !== perms) throw new TypeError("Illegal invocation");
    if (!d || typeof d !== "object") return Promise.reject(new TypeError("Failed to execute 'query' on 'Permissions': parameter 1 is not of type 'PermissionDescriptor'."));
    var st = Object.create(PermissionStatus.prototype);
    st.name = String(d.name); st.state = "prompt"; st.onchange = null;
    return Promise.resolve(st);
  }, "query");
})(globalThis);
