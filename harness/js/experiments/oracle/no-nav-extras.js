['connection','mediaDevices','keyboard','gpu','userActivation','permissions'].forEach(function (k) { delete Navigator.prototype[k]; });
