// Reference dumper for the Ultra HTML differential test (development only).
//
// Parses every sample with parse5 and prints the same compact tree dump as
// engine/tools/html_dump.cpp, one document per line. parse5 is only an oracle
// for tree construction; it is not a dependency of Ultra and is never linked
// into the product.
//
// Usage: NODE_PATH=/path/to/node_modules node difftest_html.js samples.json
'use strict';

const fs = require('fs');
const parse5 = require('parse5');

function escape(value) {
  let out = '';
  for (const ch of value) {
    if (ch === '\\') out += '\\\\';
    else if (ch === '\n') out += '\\n';
    else if (ch === '\r') out += '\\r';
    else if (ch === '\t') out += '\\t';
    else out += ch;
  }
  return out;
}

function dump(node, out) {
  switch (node.nodeName) {
    case '#document':
      out.push('doc');
      break;
    case '#documentType':
      out.push('!doctype(' + escape(node.name || '') + ')');
      return;
    case '#comment':
      out.push('<!--' + escape(node.data) + '-->');
      return;
    case '#text':
      out.push('#' + escape(node.value));
      return;
    default: {
      out.push(node.tagName);
      for (const attribute of node.attrs) {
        out.push('[' + escape(attribute.name) + '=' + escape(attribute.value) + ']');
      }
    }
  }
  const children = node.childNodes || [];
  if (children.length) {
    out.push('(');
    children.forEach((child, index) => {
      if (index) out.push(',');
      dump(child, out);
    });
    out.push(')');
  }
}

const samples = JSON.parse(fs.readFileSync(process.argv[2], 'utf8'));
for (const html of samples) {
  const out = [];
  dump(parse5.parse(html), out);
  process.stdout.write(out.join('') + '\n');
}
