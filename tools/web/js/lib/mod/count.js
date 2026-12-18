// half of a pair that import each other; a module runs once however many ask for it
import { double } from "./double.js";
globalThis.__runs = (globalThis.__runs || 0) + 1;
export let count = 0;
export const more = () => { count = double(count) + 1; return count; };
export default function runs() { return globalThis.__runs; }
