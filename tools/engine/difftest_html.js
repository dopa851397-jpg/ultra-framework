// Reference dumper for the Ultra HTML differential test (development only).
//
// Parses every sample with parse5 and prints the same compact tree dump as
// engine/tools/html_dump.cpp, one document per line. parse5 is only an oracle
// for tree construction; it is not a dependency of Ultra and is never linked
// into the product.
//
// Usage:
//   NODE_PATH=/path/to/node_modules node difftest_html.js samples.json
//   NODE_PATH=/path/to/node_modules node difftest_html.js samples.json <context-tag>
//   NODE_PATH=/path/to/node_modules node difftest_html.js samples.json <context-tag> no-scripting
//
// Without a context tag every sample is parsed as a document. With one (an HTML
// tag, or "svg:tag" / "math:tag" for a foreign context element) every sample is
// parsed as an HTML fragment, and the dump is the fragment's children.
'use strict';

const fs = require('fs');
const parse5 = require('parse5');

const HTML_NS = 'http://www.w3.org/1999/xhtml';
const SVG_NS = 'http://www.w3.org/2000/svg';
const MATHML_NS = 'http://www.w3.org/1998/Math/MathML';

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

function dumpChildren(children, out) {
  if (!children || !children.length) return;
  out.push('(');
  children.forEach((child, index) => {
    if (index) out.push(',');
    dump(child, out);
  });
  out.push(')');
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
      const ns = node.namespaceURI;
      if (ns === SVG_NS) out.push('svg:');
      else if (ns === MATHML_NS) out.push('math:');
      out.push(node.tagName);
      for (const attribute of node.attrs) {
        const name = attribute.prefix ? attribute.prefix + ':' + attribute.name : attribute.name;
        out.push('[' + escape(name) + '=' + escape(attribute.value) + ']');
      }
      // A template element is represented by its template contents.
      if (node.tagName === 'template' && ns === HTML_NS && node.content) {
        dumpChildren(node.content.childNodes, out);
        return;
      }
    }
  }
  dumpChildren(node.childNodes || [], out);
}

function makeContext(spec) {
  let namespaceURI = HTML_NS;
  let tagName = spec;
  if (spec.startsWith('svg:')) {
    namespaceURI = SVG_NS;
    tagName = spec.slice(4);
  } else if (spec.startsWith('math:')) {
    namespaceURI = MATHML_NS;
    tagName = spec.slice(5);
  }
  return { tagName, namespaceURI, attrs: [], childNodes: [] };
}

const samples = JSON.parse(fs.readFileSync(process.argv[2], 'utf8'));
// Without a context tag the third argument may be "no-scripting".
const contextSpec = process.argv[3] && process.argv[3] !== 'no-scripting' ? process.argv[3] : undefined;
const scriptingArg = contextSpec ? process.argv[4] : process.argv[3];
const options = { scriptingEnabled: scriptingArg !== 'no-scripting' };
for (const html of samples) {
  const out = [];
  if (contextSpec) {
    const fragment = parse5.parseFragment(makeContext(contextSpec), html, options);
    dumpChildren(fragment.childNodes, out);
  } else {
    dump(parse5.parse(html, options), out);
  }
  process.stdout.write(out.join('') + '\n');
}
