import * as counter from "./count.js";
export const double = n => n * 2;
export const seen = () => Object.keys(counter).sort().join(" ");
