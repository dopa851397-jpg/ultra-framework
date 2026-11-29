// Ultra minimal app — vanilla JavaScript (no DOM/CSS — Blink lands with L1/L2).
// The last expression's value is printed by the host as the eval result.
const items = [3, 1, 2];
const sorted = [...items].sort((a, b) => a - b);
console.log('hello from Ultra JS — sorted:', sorted.join(','));
sorted.join(',') === '1,2,3' ? 'MINIMAL_APP_OK' : 'MINIMAL_APP_BAD';
