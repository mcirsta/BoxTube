delete Performance.prototype.memory; delete Screen.prototype.availLeft; delete Screen.prototype.availTop;
Performance.prototype.getEntriesByType = new Proxy(function getEntriesByType() { return []; }, {});
