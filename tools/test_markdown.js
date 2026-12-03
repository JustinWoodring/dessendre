// tools/test_markdown.js — DessendreMarkdown.render, against the CommonMark examples and the page's own extensions:
//   node --test tools/test_markdown.js
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';

globalThis.window = globalThis;                                   // the UI files attach to window; no DOM in this test
createRequire(import.meta.url)('../ui/05_markdown.js');        // defines window.DessendreMarkdown
const { render } = window.DessendreMarkdown;
const noTok = s => s.replace(/ data-img="\d+"/g, '');              // image tokens are a per-process sequence
const EXT = ' target="_blank" rel="noopener noreferrer"';          // what an http(s) link gets by default

// A sample of the CommonMark 0.31.2 examples (spec.commonmark.org), verbatim: [number, markdown, html].
// Compared modulo whitespace between tags, the lang- prefix, and images (ours carry a token and may become figures).
const COMMONMARK = [
  [4, "  - foo\n\n\tbar\n", "<ul>\n<li>\n<p>foo</p>\n<p>bar</p>\n</li>\n</ul>\n"],
  [8, "    foo\n\tbar\n", "<pre><code>foo\nbar\n</code></pre>\n"],
  [14, "\\*not emphasized*\n\\<br/> not a tag\n\\[not a link](/foo)\n\\`not code`\n1\\. not a list\n\\* not a list\n\\# not a heading\n\\[foo]: /url \"not a reference\"\n\\&ouml; not a character entity\n", "<p>*not emphasized*\n&lt;br/&gt; not a tag\n[not a link](/foo)\n`not code`\n1. not a list\n* not a list\n# not a heading\n[foo]: /url &quot;not a reference&quot;\n&amp;ouml; not a character entity</p>\n"],
  [17, "`` \\[\\` ``\n", "<p><code>\\[\\`</code></p>\n"],
  [23, "[foo]\n\n[foo]: /bar\\* \"ti\\*tle\"\n", "<p><a href=\"/bar*\" title=\"ti*tle\">foo</a></p>\n"],
  [28, "&nbsp &x; &#; &#x;\n&#87654321;\n&#abcdef0;\n&ThisIsNotDefined; &hi?;\n", "<p>&amp;nbsp &amp;x; &amp;#; &amp;#x;\n&amp;#87654321;\n&amp;#abcdef0;\n&amp;ThisIsNotDefined; &amp;hi?;</p>\n"],
  [36, "    f&ouml;f&ouml;\n", "<pre><code>f&amp;ouml;f&amp;ouml;\n</code></pre>\n"],
  [40, "&#9;foo\n", "<p>\tfoo</p>\n"],
  [42, "- `one\n- two`\n", "<ul>\n<li>`one</li>\n<li>two`</li>\n</ul>\n"],
  [45, "===\n", "<p>===</p>\n"],
  [48, "    ***\n", "<pre><code>***\n</code></pre>\n"],
  [51, " - - -\n", "<hr />\n"],
  [54, "- - - -    \n", "<hr />\n"],
  [57, "- foo\n***\n- bar\n", "<ul>\n<li>foo</li>\n</ul>\n<hr />\n<ul>\n<li>bar</li>\n</ul>\n"],
  [60, "* Foo\n* * *\n* Bar\n", "<ul>\n<li>Foo</li>\n</ul>\n<hr />\n<ul>\n<li>Bar</li>\n</ul>\n"],
  [64, "#5 bolt\n\n#hashtag\n", "<p>#5 bolt</p>\n<p>#hashtag</p>\n"],
  [67, "#                  foo                     \n", "<h1>foo</h1>\n"],
  [70, "foo\n    # bar\n", "<p>foo\n# bar</p>\n"],
  [73, "### foo ###     \n", "<h3>foo</h3>\n"],
  [76, "### foo \\###\n## foo #\\##\n# foo \\#\n", "<h3>foo ###</h3>\n<h2>foo ###</h2>\n<h1>foo #</h1>\n"],
  [79, "## \n#\n### ###\n", "<h2></h2>\n<h1></h1>\n<h3></h3>\n"],
  [82, "  Foo *bar\nbaz*\t\n====\n", "<h1>Foo <em>bar\nbaz</em></h1>\n"],
  [85, "    Foo\n    ---\n\n    Foo\n---\n", "<pre><code>Foo\n---\n\nFoo\n</code></pre>\n<hr />\n"],
  [88, "Foo\n= =\n\nFoo\n--- -\n", "<p>Foo\n= =</p>\n<p>Foo</p>\n<hr />\n"],
  [91, "`Foo\n----\n`\n\n<a title=\"a lot\n---\nof dashes\"/>\n", "<h2>`Foo</h2>\n<p>`</p>\n<h2>&lt;a title=&quot;a lot</h2>\n<p>of dashes&quot;/&gt;</p>\n"],
  [94, "- Foo\n---\n", "<ul>\n<li>Foo</li>\n</ul>\n<hr />\n"],
  [97, "\n====\n", "<p>====</p>\n"],
  [100, "    foo\n---\n", "<pre><code>foo\n</code></pre>\n<hr />\n"],
  [103, "Foo\n\nbar\n---\nbaz\n", "<p>Foo</p>\n<h2>bar</h2>\n<p>baz</p>\n"],
  [106, "Foo\nbar\n\\---\nbaz\n", "<p>Foo\nbar\n---\nbaz</p>\n"],
  [109, "1.  foo\n\n    - bar\n", "<ol>\n<li>\n<p>foo</p>\n<ul>\n<li>bar</li>\n</ul>\n</li>\n</ol>\n"],
  [112, "    chunk1\n      \n      chunk2\n", "<pre><code>chunk1\n  \n  chunk2\n</code></pre>\n"],
  [115, "# Heading\n    foo\nHeading\n------\n    foo\n----\n", "<h1>Heading</h1>\n<pre><code>foo\n</code></pre>\n<h2>Heading</h2>\n<pre><code>foo\n</code></pre>\n<hr />\n"],
  [118, "    foo  \n", "<pre><code>foo  \n</code></pre>\n"],
  [121, "``\nfoo\n``\n", "<p><code>foo</code></p>\n"],
  [124, "````\naaa\n```\n``````\n", "<pre><code>aaa\n```\n</code></pre>\n"],
  [127, "`````\n\n```\naaa\n", "<pre><code>\n```\naaa\n</code></pre>\n"],
  [130, "```\n```\n", "<pre><code></code></pre>\n"],
  [133, "   ```\n   aaa\n    aaa\n  aaa\n   ```\n", "<pre><code>aaa\n aaa\naaa\n</code></pre>\n"],
  [136, "   ```\naaa\n  ```\n", "<pre><code>aaa\n</code></pre>\n"],
  [139, "~~~~~~\naaa\n~~~ ~~\n", "<pre><code>aaa\n~~~ ~~\n</code></pre>\n"],
  [142, "```ruby\ndef foo(x)\n  return 3\nend\n```\n", "<pre><code class=\"language-ruby\">def foo(x)\n  return 3\nend\n</code></pre>\n"],
  [145, "``` aa ```\nfoo\n", "<p><code>aa</code>\nfoo</p>\n"],
  [194, "[Foo*bar\\]]:my_(url) 'title (with parens)'\n\n[Foo*bar\\]]\n", "<p><a href=\"my_(url)\" title=\"title (with parens)\">Foo*bar]</a></p>\n"],
  [197, "[foo]: /url 'title\n\nwith blank line'\n\n[foo]\n", "<p>[foo]: /url 'title</p>\n<p>with blank line'</p>\n<p>[foo]</p>\n"],
  [200, "[foo]: <>\n\n[foo]\n", "<p><a href=\"\">foo</a></p>\n"],
  [203, "[foo]\n\n[foo]: url\n", "<p><a href=\"url\">foo</a></p>\n"],
  [209, "[foo]: /url \"title\" ok\n", "<p>[foo]: /url &quot;title&quot; ok</p>\n"],
  [212, "```\n[foo]: /url\n```\n\n[foo]\n", "<pre><code>[foo]: /url\n</code></pre>\n<p>[foo]</p>\n"],
  [215, "[foo]: /url\nbar\n===\n[foo]\n", "<h1>bar</h1>\n<p><a href=\"/url\">foo</a></p>\n"],
  [218, "[foo]\n\n> [foo]: /url\n", "<p><a href=\"/url\">foo</a></p>\n<blockquote>\n</blockquote>\n"],
  [221, "aaa\n\n\nbbb\n", "<p>aaa</p>\n<p>bbb</p>\n"],
  [224, "   aaa\nbbb\n", "<p>aaa\nbbb</p>\n"],
  [227, "  \n\naaa\n  \n\n# aaa\n\n  \n", "<p>aaa</p>\n<h1>aaa</h1>\n"],
  [230, "   > # Foo\n   > bar\n > baz\n", "<blockquote>\n<h1>Foo</h1>\n<p>bar\nbaz</p>\n</blockquote>\n"],
  [233, "> bar\nbaz\n> foo\n", "<blockquote>\n<p>bar\nbaz\nfoo</p>\n</blockquote>\n"],
  [236, ">     foo\n    bar\n", "<blockquote>\n<pre><code>foo\n</code></pre>\n</blockquote>\n<pre><code>bar\n</code></pre>\n"],
  [239, ">\n", "<blockquote>\n</blockquote>\n"],
  [242, "> foo\n\n> bar\n", "<blockquote>\n<p>foo</p>\n</blockquote>\n<blockquote>\n<p>bar</p>\n</blockquote>\n"],
  [245, "foo\n> bar\n", "<p>foo</p>\n<blockquote>\n<p>bar</p>\n</blockquote>\n"],
  [248, "> bar\n\nbaz\n", "<blockquote>\n<p>bar</p>\n</blockquote>\n<p>baz</p>\n"],
  [251, ">>> foo\n> bar\n>>baz\n", "<blockquote>\n<blockquote>\n<blockquote>\n<p>foo\nbar\nbaz</p>\n</blockquote>\n</blockquote>\n</blockquote>\n"],
  [256, "- one\n\n  two\n", "<ul>\n<li>\n<p>one</p>\n<p>two</p>\n</li>\n</ul>\n"],
  [260, ">>- one\n>>\n  >  > two\n", "<blockquote>\n<blockquote>\n<ul>\n<li>one</li>\n</ul>\n<p>two</p>\n</blockquote>\n</blockquote>\n"],
  [264, "- Foo\n\n      bar\n\n\n      baz\n", "<ul>\n<li>\n<p>Foo</p>\n<pre><code>bar\n\n\nbaz\n</code></pre>\n</li>\n</ul>\n"],
  [268, "003. ok\n", "<ol start=\"3\">\n<li>ok</li>\n</ol>\n"],
  [272, "    indented code\n\nparagraph\n\n    more code\n", "<pre><code>indented code\n</code></pre>\n<p>paragraph</p>\n<pre><code>more code\n</code></pre>\n"],
  [276, "-    foo\n\n  bar\n", "<ul>\n<li>foo</li>\n</ul>\n<p>bar</p>\n"],
  [280, "-\n\n  foo\n", "<ul>\n<li></li>\n</ul>\n<p>foo</p>\n"],
  [284, "*\n", "<ul>\n<li></li>\n</ul>\n"],
  [288, "   1.  A paragraph\n       with two lines.\n\n           indented code\n\n       > A block quote.\n", "<ol>\n<li>\n<p>A paragraph\nwith two lines.</p>\n<pre><code>indented code\n</code></pre>\n<blockquote>\n<p>A block quote.</p>\n</blockquote>\n</li>\n</ol>\n"],
  [292, "> 1. > Blockquote\ncontinued here.\n", "<blockquote>\n<ol>\n<li>\n<blockquote>\n<p>Blockquote\ncontinued here.</p>\n</blockquote>\n</li>\n</ol>\n</blockquote>\n"],
  [296, "10) foo\n    - bar\n", "<ol start=\"10\">\n<li>foo\n<ul>\n<li>bar</li>\n</ul>\n</li>\n</ol>\n"],
  [300, "- # Foo\n- Bar\n  ---\n  baz\n", "<ul>\n<li>\n<h1>Foo</h1>\n</li>\n<li>\n<h2>Bar</h2>\nbaz</li>\n</ul>\n"],
  [303, "Foo\n- bar\n- baz\n", "<p>Foo</p>\n<ul>\n<li>bar</li>\n<li>baz</li>\n</ul>\n"],
  [306, "- foo\n\n- bar\n\n\n- baz\n", "<ul>\n<li>\n<p>foo</p>\n</li>\n<li>\n<p>bar</p>\n</li>\n<li>\n<p>baz</p>\n</li>\n</ul>\n"],
  [312, "- a\n - b\n  - c\n   - d\n    - e\n", "<ul>\n<li>a</li>\n<li>b</li>\n<li>c</li>\n<li>d\n- e</li>\n</ul>\n"],
  [315, "* a\n*\n\n* c\n", "<ul>\n<li>\n<p>a</p>\n</li>\n<li></li>\n<li>\n<p>c</p>\n</li>\n</ul>\n"],
  [318, "- a\n- ```\n  b\n\n\n  ```\n- c\n", "<ul>\n<li>a</li>\n<li>\n<pre><code>b\n\n\n</code></pre>\n</li>\n<li>c</li>\n</ul>\n"],
  [321, "- a\n  > b\n  ```\n  c\n  ```\n- d\n", "<ul>\n<li>a\n<blockquote>\n<p>b</p>\n</blockquote>\n<pre><code>c\n</code></pre>\n</li>\n<li>d</li>\n</ul>\n"],
  [324, "1. ```\n   foo\n   ```\n\n   bar\n", "<ol>\n<li>\n<pre><code>foo\n</code></pre>\n<p>bar</p>\n</li>\n</ol>\n"],
  [327, "`hi`lo`\n", "<p><code>hi</code>lo`</p>\n"],
  [330, "` `` `\n", "<p><code>``</code></p>\n"],
  [333, "` b `\n", "<p><code> b </code></p>\n"],
  [336, "``\nfoo \n``\n", "<p><code>foo </code></p>\n"],
  [339, "``foo`bar``\n", "<p><code>foo`bar</code></p>\n"],
  [342, "[not a `link](/foo`)\n", "<p>[not a <code>link](/foo</code>)</p>\n"],
  [345, "`<https://foo.bar.`baz>`\n", "<p><code>&lt;https://foo.bar.</code>baz&gt;`</p>\n"],
  [348, "`foo\n", "<p>`foo</p>\n"],
  [353, "* a *\n", "<p>* a *</p>\n"],
  [357, "_foo bar_\n", "<p><em>foo bar</em></p>\n"],
  [361, "5_6_78\n", "<p>5_6_78</p>\n"],
  [365, "_foo*\n", "<p>_foo*</p>\n"],
  [369, "*(*foo*)*\n", "<p><em>(<em>foo</em>)</em></p>\n"],
  [373, "_(_foo_)_\n", "<p><em>(<em>foo</em>)</em></p>\n"],
  [377, "_(bar)_.\n", "<p><em>(bar)</em>.</p>\n"],
  [381, "foo**bar**\n", "<p>foo<strong>bar</strong></p>\n"],
  [385, "a__\"foo\"__\n", "<p>a__&quot;foo&quot;__</p>\n"],
  [389, "__foo, __bar__, baz__\n", "<p><strong>foo, <strong>bar</strong>, baz</strong></p>\n"],
  [393, "*(**foo**)*\n", "<p><em>(<strong>foo</strong>)</em></p>\n"],
  [397, "__foo bar __\n", "<p>__foo bar __</p>\n"],
  [401, "__пристаням__стремятся\n", "<p>__пристаням__стремятся</p>\n"],
  [405, "*foo\nbar*\n", "<p><em>foo\nbar</em></p>\n"],
  [409, "*foo *bar**\n", "<p><em>foo <em>bar</em></em></p>\n"],
  [413, "***foo** bar*\n", "<p><em><strong>foo</strong> bar</em></p>\n"],
  [417, "foo******bar*********baz\n", "<p>foo<strong><strong><strong>bar</strong></strong></strong>***baz</p>\n"],
  [421, "**** is not an empty strong emphasis\n", "<p>**** is not an empty strong emphasis</p>\n"],
  [425, "__foo __bar__ baz__\n", "<p><strong>foo <strong>bar</strong> baz</strong></p>\n"],
  [429, "**foo*bar*baz**\n", "<p><strong>foo<em>bar</em>baz</strong></p>\n"],
  [433, "**foo [*bar*](/url)**\n", "<p><strong>foo <a href=\"/url\"><em>bar</em></a></strong></p>\n"],
  [437, "foo *\\**\n", "<p>foo <em>*</em></p>\n"],
  [441, "foo **_**\n", "<p>foo <strong>_</strong></p>\n"],
  [445, "****foo*\n", "<p>***<em>foo</em></p>\n"],
  [449, "foo _\\__\n", "<p>foo <em>_</em></p>\n"],
  [453, "foo __*__\n", "<p>foo <strong>*</strong></p>\n"],
  [457, "____foo_\n", "<p>___<em>foo</em></p>\n"],
  [461, "*_foo_*\n", "<p><em><em>foo</em></em></p>\n"],
  [465, "____foo____\n", "<p><strong><strong>foo</strong></strong></p>\n"],
  [469, "*foo _bar* baz_\n", "<p><em>foo _bar</em> baz_</p>\n"],
  [473, "*[bar*](/url)\n", "<p>*<a href=\"/url\">bar*</a></p>\n"],
  [484, "[](./target.md)\n", "<p><a href=\"./target.md\"></a></p>\n"],
  [487, "[]()\n", "<p><a href=\"\"></a></p>\n"],
  [490, "[link](foo\nbar)\n", "<p>[link](foo\nbar)</p>\n"],
  [493, "[link](<foo\\>)\n", "<p>[link](&lt;foo&gt;)</p>\n"],
  [496, "[link](foo(and(bar)))\n", "<p><a href=\"foo(and(bar))\">link</a></p>\n"],
  [499, "[link](<foo(and(bar)>)\n", "<p><a href=\"foo(and(bar)\">link</a></p>\n"],
  [505, "[link](/url \"title\")\n[link](/url 'title')\n[link](/url (title))\n", "<p><a href=\"/url\" title=\"title\">link</a>\n<a href=\"/url\" title=\"title\">link</a>\n<a href=\"/url\" title=\"title\">link</a></p>\n"],
  [508, "[link](/url \"title \"and\" title\")\n", "<p>[link](/url &quot;title &quot;and&quot; title&quot;)</p>\n"],
  [511, "[link] (/uri)\n", "<p>[link] (/uri)</p>\n"],
  [514, "[link [bar](/uri)\n", "<p>[link <a href=\"/uri\">bar</a></p>\n"],
  [517, "[![moon](moon.jpg)](/uri)\n", "<p><a href=\"/uri\"><img src=\"moon.jpg\" alt=\"moon\" /></a></p>\n"],
  [520, "![[[foo](uri1)](uri2)](uri3)\n", "<p><img src=\"uri3\" alt=\"[foo](uri2)\" /></p>\n"],
  [523, "*foo [bar* baz]\n", "<p><em>foo [bar</em> baz]</p>\n"],
  [529, "[link \\[bar][ref]\n\n[ref]: /uri\n", "<p><a href=\"/uri\">link [bar</a></p>\n"],
  [532, "[foo [bar](/uri)][ref]\n\n[ref]: /uri\n", "<p>[foo <a href=\"/uri\">bar</a>]<a href=\"/uri\">ref</a></p>\n"],
  [535, "[foo *bar][ref]*\n\n[ref]: /uri\n", "<p><a href=\"/uri\">foo *bar</a>*</p>\n"],
  [541, "[Foo\n  bar]: /url\n\n[Baz][Foo bar]\n", "<p><a href=\"/url\">Baz</a></p>\n"],
  [544, "[foo]: /url1\n\n[foo]: /url2\n\n[bar][foo]\n", "<p><a href=\"/url1\">bar</a></p>\n"],
  [547, "[foo][ref[bar]]\n\n[ref[bar]]: /uri\n", "<p>[foo][ref[bar]]</p>\n<p>[ref[bar]]: /uri</p>\n"],
  [550, "[bar\\\\]: /uri\n\n[bar\\\\]\n", "<p><a href=\"/uri\">bar\\</a></p>\n"],
  [553, "[foo][]\n\n[foo]: /url \"title\"\n", "<p><a href=\"/url\" title=\"title\">foo</a></p>\n"],
  [556, "[foo] \n[]\n\n[foo]: /url \"title\"\n", "<p><a href=\"/url\" title=\"title\">foo</a>\n[]</p>\n"],
  [559, "[[*foo* bar]]\n\n[*foo* bar]: /url \"title\"\n", "<p>[<a href=\"/url\" title=\"title\"><em>foo</em> bar</a>]</p>\n"],
  [562, "[foo] bar\n\n[foo]: /url\n", "<p><a href=\"/url\">foo</a> bar</p>\n"],
  [565, "[foo][bar]\n\n[foo]: /url1\n[bar]: /url2\n", "<p><a href=\"/url2\">foo</a></p>\n"],
  [568, "[foo](not a link)\n\n[foo]: /url1\n", "<p><a href=\"/url1\">foo</a>(not a link)</p>\n"],
  [571, "[foo][bar][baz]\n\n[baz]: /url1\n[foo]: /url2\n", "<p>[foo]<a href=\"/url1\">bar</a></p>\n"],
  [573, "![foo *bar*]\n\n[foo *bar*]: train.jpg \"train & tracks\"\n", "<p><img src=\"train.jpg\" alt=\"foo bar\" title=\"train &amp; tracks\" /></p>\n"],
  [575, "![foo [bar](/url)](/url2)\n", "<p><img src=\"/url2\" alt=\"foo bar\" /></p>\n"],
  [577, "![foo *bar*][foobar]\n\n[FOOBAR]: train.jpg \"train & tracks\"\n", "<p><img src=\"train.jpg\" alt=\"foo bar\" title=\"train &amp; tracks\" /></p>\n"],
  [579, "My ![foo bar](/path/to/train.jpg  \"title\"   )\n", "<p>My <img src=\"/path/to/train.jpg\" alt=\"foo bar\" title=\"title\" /></p>\n"],
  [583, "![foo][bar]\n\n[BAR]: /url\n", "<p><img src=\"/url\" alt=\"foo\" /></p>\n"],
  [585, "![*foo* bar][]\n\n[*foo* bar]: /url \"title\"\n", "<p><img src=\"/url\" alt=\"foo bar\" title=\"title\" /></p>\n"],
  [587, "![foo] \n[]\n\n[foo]: /url \"title\"\n", "<p><img src=\"/url\" alt=\"foo\" title=\"title\" />\n[]</p>\n"],
  [589, "![*foo* bar]\n\n[*foo* bar]: /url \"title\"\n", "<p><img src=\"/url\" alt=\"foo bar\" title=\"title\" /></p>\n"],
  [591, "![Foo]\n\n[foo]: /url \"title\"\n", "<p><img src=\"/url\" alt=\"Foo\" title=\"title\" /></p>\n"],
  [593, "\\![foo]\n\n[foo]: /url \"title\"\n", "<p>!<a href=\"/url\" title=\"title\">foo</a></p>\n"],
  [609, "<m:abc>\n", "<p>&lt;m:abc&gt;</p>\n"],
  [635, "foo       \nbaz\n", "<p>foo<br />\nbaz</p>\n"],
  [638, "*foo  \nbar*\n", "<p><em>foo<br />\nbar</em></p>\n"],
  [641, "`code\\\nspan`\n", "<p><code>code\\ span</code></p>\n"],
  [644, "foo\\\n", "<p>foo\\</p>\n"],
  [647, "### foo  \n", "<h3>foo</h3>\n"],
  [649, "foo \n baz\n", "<p>foo\nbaz</p>\n"],
  [651, "Foo χρῆν\n", "<p>Foo χρῆν</p>\n"],
];
const ws = h => h.replace(/>\s+</g, '><');
const ours = h => ws(noTok(h).replace(/ data-src="[^"]*"/g, '').replace(/<figure class="md-fig">([\s\S]*?)<figcaption>[\s\S]*?<\/figcaption><\/figure>/g, '<p>$1</p>'));
const theirs = h => ws(h.replace(/language-/g, 'lang-').replace(/ \/>/g, '>'));
const cases = (list, opts) => { for (const [md, html] of list) assert.equal(render(md, opts), html, md); };

test('matches a sample of the CommonMark 0.31.2 examples', () => {
  for (const [n, md, html] of COMMONMARK) assert.equal(ours(render(md)), theirs(html), `example ${n}`);
});

test('headings: ATX, Setext, closing hashes', () => {
  cases([['# Title', '<h1>Title</h1>\n'], ['###### Deep', '<h6>Deep</h6>\n'], ['####### Seven', '<p>####### Seven</p>\n'],
    ['## Title ##  ', '<h2>Title</h2>\n'], ['Setext\n===', '<h1>Setext</h1>\n'], ['Setext\n---', '<h2>Setext</h2>\n'],
    ['Foo\n---\nbar', '<h2>Foo</h2>\n<p>bar</p>\n'], ['Foo\n***\nbar', '<p>Foo</p>\n<hr>\n<p>bar</p>\n']]);
});

test('paragraphs and line breaks', () => {
  cases([['a\n\nb', '<p>a</p>\n<p>b</p>\n'], ['a\nb', '<p>a\nb</p>\n'], ['a  \nb', '<p>a<br>\nb</p>\n'], ['a\\\nb', '<p>a<br>\nb</p>\n'], ['a \nb', '<p>a\nb</p>\n']]);
});

test('emphasis: * _ ** __ ~~ with flanking and rule-of-3 cases', () => {
  cases([['~~gone~~', '<p><del>gone</del></p>\n'], ['~~*foo*bar~~', '<p><del><em>foo</em>bar</del></p>\n'],
    ['~~Hi~ Hello~ there~ anonymous~~', '<p><del>Hi</del> Hello~ there~ anonymous~~</p>\n'], ['foo ~~~bar~~~ baz', '<p>foo ~~~bar~~~ baz</p>\n'],
    ['***foo** bar*', '<p><em><strong>foo</strong> bar</em></p>\n'], ['*foo _bar* baz_', '<p><em>foo _bar</em> baz_</p>\n'],
    ['*foo __bar *baz bim__ bam*', '<p><em>foo <strong>bar *baz bim</strong> bam</em></p>\n'], ['_foo_bar_', '<p><em>foo_bar</em></p>\n']]);
});

test('inline code keeps < and & literal, escaped', () => {
  cases([['a `<b>` & `c&d`', '<p>a <code>&lt;b&gt;</code> &amp; <code>c&amp;d</code></p>\n'], ['`` ` ``', '<p><code>`</code></p>\n']]);
});

test('fenced code: backticks and tildes, info string becomes lang-xxx, contents fully escaped', () => {
  assert.equal(render('```rust\nlet x = a < b && c > d;\n```\n'), '<pre><code class="lang-rust">let x = a &lt; b &amp;&amp; c &gt; d;\n</code></pre>\n');
  assert.equal(render('~~~html\n<script>alert("x")</script>\n~~~\n'), '<pre><code class="lang-html">&lt;script&gt;alert(&quot;x&quot;)&lt;/script&gt;\n</code></pre>\n');
  assert.equal(render('```\nno language\n```\n'), '<pre><code>no language\n</code></pre>\n');
  assert.equal(render('```toml title="x"\n[package]\n```\n'), '<pre><code class="lang-toml">[package]\n</code></pre>\n');
  assert.equal(render('````\n```\nstill code\n````\n'), '<pre><code>```\nstill code\n</code></pre>\n');
  assert.equal(render('``` ```\nfoo\n```\n'), '<p><code> </code>\nfoo</p>\n<pre><code></code></pre>\n');
  cases([['    line <b>one</b>\n\nparagraph', '<pre><code>line &lt;b&gt;one&lt;/b&gt;\n</code></pre>\n<p>paragraph</p>\n'], ['Foo\n    not a code block', '<p>Foo\nnot a code block</p>\n']]);
});

test('block quotes, nested and lazy', () => {
  cases([['> foo\n> bar', '<blockquote>\n<p>foo\nbar</p>\n</blockquote>\n'], ['> foo\nbar', '<blockquote>\n<p>foo\nbar</p>\n</blockquote>\n'],
    ['> > foo\nbar', '<blockquote>\n<blockquote>\n<p>foo\nbar</p>\n</blockquote>\n</blockquote>\n'], ['> foo\n    - bar', '<blockquote>\n<p>foo\n- bar</p>\n</blockquote>\n'],
    ['> foo\nbar\n===', '<blockquote>\n<p>foo\nbar\n===</p>\n</blockquote>\n'], ['> foo\n---', '<blockquote>\n<p>foo</p>\n</blockquote>\n<hr>\n']]);
});

test('lists: nested, tight and loose, ordered start', () => {
  assert.equal(render('- foo\n  - bar\n    - baz\n'), '<ul>\n<li>foo\n<ul>\n<li>bar\n<ul>\n<li>baz</li>\n</ul>\n</li>\n</ul>\n</li>\n</ul>\n');
  assert.equal(render('- foo\n\n- bar\n'), '<ul>\n<li><p>foo</p>\n</li>\n<li><p>bar</p>\n</li>\n</ul>\n');
  assert.equal(render('- a\n - b\n  - c\n   - d\n    - e\n'), '<ul>\n<li>a</li>\n<li>b</li>\n<li>c</li>\n<li>d\n- e</li>\n</ul>\n');
  assert.equal(render('10) foo\n    - bar\n'), '<ol start="10">\n<li>foo\n<ul>\n<li>bar</li>\n</ul>\n</li>\n</ol>\n');
  assert.equal(render('* a\n*\n\n* c\n'), '<ul>\n<li><p>a</p>\n</li>\n<li></li>\n<li><p>c</p>\n</li>\n</ul>\n');
  assert.equal(render('1.  A paragraph\n    with two lines.\n\n        indented code\n\n    > A block quote.\n'), '<ol>\n<li><p>A paragraph\nwith two lines.</p>\n<pre><code>indented code\n</code></pre>\n<blockquote>\n<p>A block quote.</p>\n</blockquote>\n</li>\n</ol>\n');
});

test('thematic breaks', () => {
  for (const md of ['***', '---', '___', ' * * * ', '- - - -']) assert.equal(render(md + '\n'), '<hr>\n', md);
  assert.equal(render('- foo\n***\n- bar\n'), '<ul>\n<li>foo</li>\n</ul>\n<hr>\n<ul>\n<li>bar</li>\n</ul>\n');
  assert.equal(render('* Foo\n* * *\n* Bar\n'), '<ul>\n<li>Foo</li>\n</ul>\n<hr>\n<ul>\n<li>Bar</li>\n</ul>\n');
});

test('links: inline, reference, autolink, bare URL, and the opts.link policy', () => {
  cases([['[link](/uri "title")', '<p><a href="/uri" title="title">link</a></p>\n'], ['[link [foo [bar]]](/uri)', '<p><a href="/uri">link [foo [bar]]</a></p>\n'],
    ['[foo [bar](/uri)](/uri)', '<p>[foo <a href="/uri">bar</a>](/uri)</p>\n'], ['[foo]: /url1\n\n[foo]: /url2\n\n[bar][foo]', '<p><a href="/url1">bar</a></p>\n'],
    ['[foo][]\n\n[foo]: /url "title"', '<p><a href="/url" title="title">foo</a></p>\n'], ['[foo]: /url\n===\n[foo]', '<p>===\n<a href="/url">foo</a></p>\n'],
    ['<https://example.com/?find=\\*>', `<p><a href="https://example.com/?find=\\*"${EXT}>https://example.com/?find=\\*</a></p>\n`],
    ['<foo@bar.example.com>', `<p><a href="mailto:foo@bar.example.com"${EXT}>foo@bar.example.com</a></p>\n`],
    ['see https://github.com/Capibara-Tools now, or http://doi.org/x_(y).\n', `<p>see <a href="https://github.com/Capibara-Tools"${EXT}>https://github.com/Capibara-Tools</a> now, or <a href="http://doi.org/x_(y)"${EXT}>http://doi.org/x_(y)</a>.</p>\n`],
    ['*https://example.com/a_b* and (www.x.org)\n', `<p><em><a href="https://example.com/a_b"${EXT}>https://example.com/a_b</a></em> and (<a href="http://www.x.org"${EXT}>www.x.org</a>)</p>\n`],
    ['not a url: example.com or http:// localhost\n', '<p>not a url: example.com or http:// localhost</p>\n']]);
  // the caller marks internal links and may refuse one (plain text)
  const opts = { link: href => href.startsWith('/') ? { href: '#', attrs: `data-j="${href.slice(1)}"` } : href.startsWith('https:') ? { href, attrs: 'target="_blank"' } : null };
  assert.equal(render('[in](/blog/slatron) [out](https://x.org) [mail](mailto:a@b.c)', opts), '<p><a href="#" data-j="blog/slatron">in</a> <a href="https://x.org" target="_blank">out</a> mail</p>\n');
  assert.equal(render('[ref][r]\n\n[r]: /now "t"', opts), '<p><a href="#" data-j="now" title="t">ref</a></p>\n');
  assert.equal(render('[poster](blob:http://h/1)', { link: h => ({ href: h, attrs: 'data-name="poster.pdf"' }) }), '<p><a href="blob:http://h/1" data-name="poster.pdf">poster</a></p>\n');   // a file beside the entry, in the pack
});

test('javascript: and data: hrefs never become links', () => {
  for (const md of ['[x](javascript:alert(1))', '[x](JavaScript:alert(1))', '[x](java\tscript:alert(1))', '[x](java\nscript:alert(1))',
    '[x](data:text/html;base64,AAAA)', '[x](vbscript:x)', '[x](file:///etc/passwd)', '<javascript:alert(1)>', '[x]\n\n[x]: javascript:alert(1)', '[x]( javascript:alert(1) )']) {
    assert.doesNotMatch(render(md), /<a[ >]|href=/, md);   // text, never an anchor
  }
  // even when the caller hands back an unsafe href
  assert.equal(render('[x](/ok)', { link: () => ({ href: 'javascript:alert(1)', attrs: '' }) }), '<p>x</p>\n');
});

test('images: alt and title, resolved src, promised src, and the framed placeholder', () => {
  assert.equal(noTok(render('![alt *em*](./pic.jpg "the title")')), '<figure class="md-fig"><img src="./pic.jpg" data-src="./pic.jpg" alt="alt em" title="the title"><figcaption>the title</figcaption></figure>\n');
  assert.equal(noTok(render('text ![a](x.png) inline')), '<p>text <img src="x.png" data-src="x.png" alt="a"> inline</p>\n');
  assert.equal(render('![a](x.png) and ![b](y.png)', { image: () => null }), '<p><span class="md-broken" role="img" aria-label="a" data-nospeak><span class="md-broken-frame">x.png</span></span> and <span class="md-broken" role="img" aria-label="b" data-nospeak><span class="md-broken-frame">y.png</span></span></p>\n');
  assert.equal(noTok(render('![a](./dir/pic.png)', { image: () => '/blob/1' })), '<figure class="md-fig"><img src="/blob/1" data-src="./dir/pic.png" alt="a"><figcaption>a</figcaption></figure>\n');
  const promised = noTok(render('![a](./dir/pic.png)', { image: src => Promise.resolve('/blob/1') }));
  assert.equal(promised, '<figure class="md-fig"><img data-src="./dir/pic.png" alt="a"><figcaption>a</figcaption></figure>\n');   // src arrives when the promise does
  assert.equal(noTok(render('![a](missing.jpg)', { image: () => Promise.resolve(null) })), '<figure class="md-fig"><img data-src="missing.jpg" alt="a"><figcaption>a</figcaption></figure>\n');
  assert.equal(render('![a](javascript:alert(1))'), '<figure class="md-fig md-missing"><span class="md-broken" role="img" aria-label="a" data-nospeak><span class="md-broken-frame">javascript:alert(1)</span></span><figcaption>a</figcaption></figure>\n');
  assert.equal(noTok(render('![<img src=x onerror=alert(1)>](u "t>")')), '<figure class="md-fig"><img src="u" data-src="u" alt="&lt;img src=x onerror=alert(1)&gt;" title="t&gt;"><figcaption>t&gt;</figcaption></figure>\n');
});

test('tables: alignment, escaped pipes, ragged rows, interruption', () => {
  assert.equal(render('| a | b | c |\n| :--- | :---: | ---: |\n| 1 | 2 | 3 |'), '<table>\n<thead>\n<tr><th style="text-align:left">a</th><th style="text-align:center">b</th><th style="text-align:right">c</th></tr>\n</thead>\n<tbody>\n<tr><td style="text-align:left">1</td><td style="text-align:center">2</td><td style="text-align:right">3</td></tr>\n</tbody>\n</table>\n');
  assert.equal(render('a|b\n-|-\n| x \\| y | `z\\|w` |'), '<table>\n<thead>\n<tr><th>a</th><th>b</th></tr>\n</thead>\n<tbody>\n<tr><td>x | y</td><td><code>z|w</code></td></tr>\n</tbody>\n</table>\n');
  assert.equal(render('| a | b |\n| --- | --- |\n| short |\n| d | e | f |'), '<table>\n<thead>\n<tr><th>a</th><th>b</th></tr>\n</thead>\n<tbody>\n<tr><td>short</td><td></td></tr>\n<tr><td>d</td><td>e</td></tr>\n</tbody>\n</table>\n');
  assert.equal(render('| a |\n| --- |\n| b |\n> quote'), '<table>\n<thead>\n<tr><th>a</th></tr>\n</thead>\n<tbody>\n<tr><td>b</td></tr>\n</tbody>\n</table>\n<blockquote>\n<p>quote</p>\n</blockquote>\n');
  assert.equal(render('no pipes here\n--- | ---'), '<p>no pipes here\n--- | ---</p>\n');
});

test('backslash escapes and entities', () => {
  cases([['\\<em>', '<p>&lt;em&gt;</p>\n'], ['\\*not emphasized\\*', '<p>*not emphasized*</p>\n'], ['\\emplace{tic}', '<p>\\emplace{tic}</p>\n'],
    ['\\# not a heading', '<p># not a heading</p>\n'], ['&nbsp; &amp; &copy; &AElig;', '<p>\u00a0 &amp; © Æ</p>\n'], ['&#35; &#1234; &#992; &#0;', '<p># Ӓ Ϡ \uFFFD</p>\n'],
    ['&#X22; &#XD06; &#xcab;', '<p>&quot; ആ ಫ</p>\n'], ['&madeUpEntity;', '<p>&amp;madeUpEntity;</p>\n'], ['foo@bar.example.com', '<p>foo@bar.example.com</p>\n']]);
});

test('raw HTML is escaped, never passed through', () => {
  assert.equal(render('<div class="x">\n<span>hi</span>\n</div>\n'), '<pre class="md-raw">&lt;div class=&quot;x&quot;&gt;\n&lt;span&gt;hi&lt;/span&gt;\n&lt;/div&gt;</pre>\n');
  assert.equal(render('a <b>bold</b> <img src=x onerror=alert(1)> c\n'), '<p>a &lt;b&gt;bold&lt;/b&gt; &lt;img src=x onerror=alert(1)&gt; c</p>\n');
  assert.equal(render('<!-- a comment -->\n'), '<pre class="md-raw">&lt;!-- a comment --&gt;</pre>\n');
  assert.equal(render('<a href="x">y</a>\n'), '<p>&lt;a href=&quot;x&quot;&gt;y&lt;/a&gt;</p>\n');
  assert.equal(render('x <https://ok.example>\n'), `<p>x <a href="https://ok.example"${EXT}>https://ok.example</a></p>\n`);
});

test('the output is well-formed: every open tag closes, in order', () => {
  const sink = render(['# T <b>', '', 'Paragraph with *em*, **strong**, `code <x>`', 'a [link](/u "t\\"q") and <https://x.y> &', '',
    '- one', '- two', '  1. <i>nested</i>', '', '> quote *x*', '> > deep', '', '```js', 'if (a < b && c > d) {', '```', '', '| a | b |', '|---|:-:|', '| `<` | y |', '',
    '![alt](./p.jpg "ti\\"tle")', '', '---', '', '~~del~~ text\\'].join('\n'));
  const stack = [];
  for (const m of sink.matchAll(/<(\/?)([a-z0-9]+)([^>]*)>/g)) {
    const attrs = m[3];
    assert.ok(attrs === '' || attrs.startsWith(' '), `malformed tag ${m[0]}`);
    if (m[1]) assert.equal(stack.pop(), m[2], `stray </${m[2]}>`);
    else if (!['img', 'br', 'hr'].includes(m[2])) stack.push(m[2]);
  }
  assert.deepEqual(stack, []);
  assert.doesNotMatch(sink.replace(/<pre class="md-raw">[\s\S]*?<\/pre>/g, ''), /<(div|span|script|b|i)>/);
});
