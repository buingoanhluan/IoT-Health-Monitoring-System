// Copy to config.local.js; use a dedicated test project and restricted MQTT account.
// All values in browser JavaScript are visible to users. Never use a privileged credential here.
window.HEALTH_MONITOR_CONFIG = {
  firebase: {
    apiKey: "", authDomain: "", databaseURL: "", projectId: "",
    storageBucket: "", messagingSenderId: "", appId: ""
  },
  mqtt: { host: "", username: "", password: "" }
};
