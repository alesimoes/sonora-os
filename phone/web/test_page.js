// SPDX-License-Identifier: GPL-3.0-or-later
//
// The page as the helper assembles it: the script parses, every id it reaches
// for is in the markup, and both languages say the same things.
//   node phone/web/test_page.js
'use strict';
const assert = require('assert');
const fs = require('fs');
const read = name => fs.readFileSync(__dirname + '/' + name, 'utf8');

const html = read('page.html');
const script = ['buffer.js', 'loudness.js', 'player.js', 'link.js', 'page.js'].map(read).join('');
assert.strictEqual(html.split('/*PHONE_SCRIPT*/').length, 2);
assert.ok(!(html + script).includes(')SONORA_PAGE'), 'would end the C++ raw string');
assert.ok(!script.includes('</script'), 'would end the page script early');
new Function(script);

const ids = new Set([...html.matchAll(/id="([\w-]+)"/g)].map(m => m[1]));
for (const [, id] of script.matchAll(/\$\('([\w-]+)'\)/g)) {
  assert.ok(ids.has(id) || ids.has(id + '0') || ids.has(id + 'auto'), 'no element ' + id);
}

const words = new Function(read('page.js').match(/const WORDS = (\{[\s\S]*?\n\});/)[0] + 'return WORDS;')();
assert.deepStrictEqual(Object.keys(words.pt).sort(), Object.keys(words.en).sort());
for (const language of Object.values(words)) assert.ok(!Object.values(language).includes('caiu'));
assert.ok(!html.includes('type="range" id="delay"') && !ids.has('delay'), 'the delay is not a slider');

const manifest = JSON.parse(read('manifest.webmanifest'));
assert.strictEqual(manifest.display, 'fullscreen');
assert.strictEqual(words.pt.rewind, 'Voltar ao início');
assert.ok(ids.has('rewind') && read('page.js').includes("helper.command('/start')"));
// Forcing a rate is a way to a silent speaker; iOS needs the session type.
assert.ok(!/new Context\([^)]*sampleRate/.test(script) && !script.includes('options.sampleRate'));
assert.ok(script.includes("navigator.audioSession.type = 'playback'"));
// One continuous pulled output, not a source per block (ADR-0361 section 9);
// the only buffer source left is the one-sample unlock inside the tap.
assert.ok(script.includes('createScriptProcessor') && script.includes('onaudioprocess'));
assert.strictEqual(script.split('createBufferSource').length, 2);
assert.ok(script.includes("'/stats'") && script.includes("'X-Sonora': '1'"));
console.log('ok page');
