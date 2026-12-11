// external.html's first script: a library the inline script after it calls
window.Greeter = class {
  constructor(name) { this.name = name; }
  card() { const d = document.createElement("div"); d.className = "card"; d.innerHTML = `<h2>Hello, ${this.name}</h2><p>From an external script.</p>`; return d; }
};
document.documentElement.dataset.lib = "greet";
