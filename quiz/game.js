(function () {
	'use strict';

	var PARTS = [
		{ id: 'config',  name: 'CONFIG',  full: 'A - config & routing',       color: '#ffb347' },
		{ id: 'net',     name: 'NET',     full: 'B - sockets & event loop',   color: '#3ef0ff' },
		{ id: 'http',    name: 'HTTP',    full: 'C - requests & responses',   color: '#b388ff' },
		{ id: 'cgi',     name: 'CGI',     full: 'scripts, forks & pipes',     color: '#39ff88' },
		{ id: 'general', name: 'GENERAL', full: 'subject & architecture',     color: '#ff6ec7' }
	];
	var PER_BLOCK = 10;
	var SAVE_KEY = 'webserv-quiz-v1';
	var TAG_COLORS = ['#3ef0ff', '#ffb347', '#ff6ec7', '#39ff88', '#b388ff', '#ffe66d', '#ff8a65', '#80cbc4'];
	var TYPE_LABEL = {
		single: 'PICK ONE',
		odd: 'FIND THE FALSE ONE',
		multi: 'SELECT ALL THAT APPLY',
		match: 'MATCH THE PAIRS',
		order: 'PUT IN ORDER'
	};
	var LINK_STATE = ['LISTEN', 'SYN_SENT', 'SYN_RCVD', 'ACK', 'HANDSHAKE', 'ESTABLISHED'];

	var byId = {};		// question id -> question
	var state = null;	// the game in progress, saved to localStorage
	var answered = false;	// feedback is on screen, waiting for "next"
	var current = null;	// render context of the question on screen

	/* ---------- helpers ---------- */

	function $(id) { return document.getElementById(id); }

	function el(tag, cls, html) {
		var e = document.createElement(tag);
		if (cls) e.className = cls;
		if (html !== undefined) e.innerHTML = html;
		return e;
	}

	function esc(s) {
		return String(s).replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;');
	}

	// `code` and **bold** in question text
	function fmt(s) {
		return esc(s)
			.replace(/`([^`]+)`/g, '<code>$1</code>')
			.replace(/\*\*([^*]+)\*\*/g, '<strong>$1</strong>');
	}

	function shuffle(a) {
		a = a.slice();
		for (var i = a.length - 1; i > 0; i--) {
			var j = Math.floor(Math.random() * (i + 1));
			var t = a[i]; a[i] = a[j]; a[j] = t;
		}
		return a;
	}

	function range(n) {
		var r = [];
		for (var i = 0; i < n; i++) r.push(i);
		return r;
	}

	function hash(s) {
		var h = 5381;
		for (var i = 0; i < s.length; i++) h = ((h << 5) + h + s.charCodeAt(i)) | 0;
		return (h >>> 0).toString(36);
	}

	function part(id) {
		for (var i = 0; i < PARTS.length; i++) if (PARTS[i].id === id) return PARTS[i];
		return null;
	}

	function show(screen) {
		['start', 'hub', 'block'].forEach(function (s) {
			$('screen-' + s).classList.toggle('hidden', s !== screen);
		});
		window.scrollTo(0, 0);
	}

	/* ---------- the bank ---------- */

	function indexBank() {
		PARTS.forEach(function (p) {
			(QUIZ_BANK[p.id] || []).forEach(function (q) {
				q.part = p.id;
				q.mode = q.mode || 'basic';
				q.id = p.id + '-' + hash(q.type + q.q + JSON.stringify(q.options || q.pairs || q.items));
				byId[q.id] = q;
			});
		});
	}

	// Advanced draws from the advanced questions; a part with too few is topped up
	// from its basic ones.
	function pick(partId, mode) {
		var all = QUIZ_BANK[partId] || [];
		var main = shuffle(all.filter(function (q) { return q.mode === mode; }));
		if (main.length < PER_BLOCK) {
			var rest = shuffle(all.filter(function (q) { return q.mode !== mode; }));
			main = main.concat(rest.slice(0, PER_BLOCK - main.length));
		}
		return main.slice(0, PER_BLOCK).map(function (q) { return q.id; });
	}

	/* ---------- state ---------- */

	function newGame(mode) {
		state = { mode: mode, started: Date.now(), finished: 0, blocks: {} };
		PARTS.forEach(function (p) {
			var ids = pick(p.id, mode);
			state.blocks[p.id] = { ids: ids, queue: ids.slice(), done: [], fails: {}, attempts: 0 };
		});
		save();
	}

	function save() {
		try { localStorage.setItem(SAVE_KEY, JSON.stringify(state)); } catch (e) { /* private mode */ }
	}

	function load() {
		try {
			var s = JSON.parse(localStorage.getItem(SAVE_KEY));
			if (!s || !s.blocks) return null;
			for (var k in s.blocks) {
				var b = s.blocks[k];
				for (var i = 0; i < b.ids.length; i++)
					if (!byId[b.ids[i]]) return null;	// the bank changed: start over
			}
			return s;
		} catch (e) {
			return null;
		}
	}

	function blockDone(pid) {
		var b = state.blocks[pid];
		return b.queue.length === 0;
	}

	function doneCount() {
		return PARTS.filter(function (p) { return blockDone(p.id); }).length;
	}

	/* ---------- start screen ---------- */

	function showStart() {
		var saved = load();
		var resume = $('btn-resume');
		if (saved && !saved.finished) {
			var n = 0;
			for (var k in saved.blocks) if (saved.blocks[k].queue.length === 0) n++;
			resume.textContent = 'resume ' + saved.mode + ' game (' + n + '/5 linked)';
			resume.classList.remove('hidden');
			resume.onclick = function () { state = saved; showHub(false); };
		} else {
			resume.classList.add('hidden');
		}
		show('start');
	}

	/* ---------- hub + ring ---------- */

	var SVGNS = 'http://www.w3.org/2000/svg';

	function svg(tag, attrs, parent) {
		var e = document.createElementNS(SVGNS, tag);
		for (var k in attrs) e.setAttribute(k, attrs[k]);
		if (parent) parent.appendChild(e);
		return e;
	}

	function polar(deg, r) {
		var a = (deg - 90) * Math.PI / 180;
		return [150 + r * Math.cos(a), 150 + r * Math.sin(a)];
	}

	function arc(from, to, r) {
		var a = polar(from, r), b = polar(to, r);
		return 'M' + a[0].toFixed(2) + ' ' + a[1].toFixed(2) +
			' A' + r + ' ' + r + ' 0 0 1 ' + b[0].toFixed(2) + ' ' + b[1].toFixed(2);
	}

	function drawRing(flashPart) {
		var ring = $('ring');
		var n = doneCount();
		ring.innerHTML = '';
		ring.classList.toggle('established', n === PARTS.length);

		var R = 112, GAP = 3, step = 360 / PARTS.length;
		var fills = [];
		PARTS.forEach(function (p, i) {
			var b = state.blocks[p.id];
			var from = i * step + GAP, to = (i + 1) * step - GAP;
			var g = svg('g', { 'class': 'seg' + (blockDone(p.id) ? ' complete' : '') }, ring);
			g.style.color = p.color;
			svg('path', { d: arc(from, to, R), 'class': 'seg-track' }, g);
			var f = svg('path', { d: arc(from, to, R), 'class': 'seg-fill', stroke: p.color, pathLength: 100 }, g);
			var pct = Math.round(100 * b.done.length / b.ids.length);
			fills.push([f, pct]);
			f.setAttribute('stroke-dasharray', (p.id === flashPart ? Math.max(0, pct - 10) : pct) + ' 100');
			var lp = polar((from + to) / 2, R + 32);
			var t = svg('text', { x: lp[0], y: lp[1], 'class': 'seg-label' }, g);
			t.textContent = p.name;
			var title = svg('title', {}, g);
			title.textContent = p.name + ': ' + b.done.length + '/' + b.ids.length;
			g.addEventListener('click', function () { openBlock(p.id); });
			if (p.id === flashPart && blockDone(p.id)) g.classList.add('flash');
		});
		// let the browser paint the old length, then animate to the new one
		requestAnimationFrame(function () {
			requestAnimationFrame(function () {
				fills.forEach(function (x) { x[0].setAttribute('stroke-dasharray', x[1] + ' 100'); });
			});
		});

		svg('circle', { cx: 150, cy: 150, r: 74, 'class': 'core' }, ring);
		var big = svg('text', { x: 150, y: 152, 'class': 'core-big' }, ring);
		var small = svg('text', { x: 150, y: 178, 'class': 'core-small' }, ring);
		if (n === PARTS.length) {
			big.textContent = '200 OK';
			small.textContent = 'ESTABLISHED';
			for (var w = 0; w < 3; w++) {
				var c = svg('circle', { cx: 150, cy: 150, r: 70, 'class': 'wave' }, ring);
				c.style.animationDelay = (w * 0.8) + 's';
			}
			for (var k = 0; k < 5; k++) {
				var pk = svg('circle', { r: 3.5, 'class': 'packet' }, ring);
				var m = svg('animateMotion', {
					dur: '3s', repeatCount: 'indefinite', begin: (k * 0.6) + 's',
					path: 'M150 ' + (150 - R) + ' A' + R + ' ' + R + ' 0 1 1 149.99 ' + (150 - R)
				}, pk);
				m.textContent = '';
			}
		} else {
			big.textContent = n + '/' + PARTS.length;
			small.textContent = LINK_STATE[n];
		}
	}

	function drawCards() {
		var box = $('hub-cards');
		box.innerHTML = '';
		PARTS.forEach(function (p) {
			var b = state.blocks[p.id];
			var c = el('button', 'part-card' + (blockDone(p.id) ? ' complete' : ''));
			c.style.setProperty('--c', p.color);
			var prog = blockDone(p.id) ? 'LINKED' : (b.done.length + '/' + b.ids.length +
				(b.done.length || b.attempts ? '' : ' - start'));
			c.innerHTML = '<div class="pc-name">' + p.name + '</div>' +
				'<div class="pc-full">' + esc(p.full) + '</div>' +
				'<div class="pc-prog">' + prog + '</div>';
			c.addEventListener('click', function () { openBlock(p.id); });
			box.appendChild(c);
		});
	}

	function showHub(flashPart) {
		$('hub-mode').textContent = state.mode.toUpperCase();
		drawRing(flashPart);
		drawCards();
		var all = doneCount() === PARTS.length;
		$('hub-cards').classList.toggle('hidden', all);
		$('final').classList.toggle('hidden', !all);
		show('hub');
		if (all) showFinal();
	}

	/* ---------- the end ---------- */

	function showFinal() {
		if (!state.finished) {
			state.finished = Date.now();
			save();
		}
		var total = 0, first = 0, attempts = 0, given = 0;
		PARTS.forEach(function (p) {
			var b = state.blocks[p.id];
			total += b.ids.length;
			attempts += b.attempts;
			b.ids.forEach(function (id) {
				if (!b.fails[id] && !(b.given && b.given[id])) first++;
				if (b.given && b.given[id]) given++;
			});
		});
		var mins = Math.max(1, Math.round((state.finished - state.started) / 60000));

		var stats = $('final-stats');
		var perPart = $('final-parts');
		stats.innerHTML = '';
		perPart.innerHTML = '';
		$('btn-switch').textContent = 'play ' + (state.mode === 'basic' ? 'advanced' : 'basic');
		[
			[first + '/' + total, 'RIGHT FIRST TRY'],
			[(attempts - total) + '', 'RETRANSMISSIONS'],
			[given + '', 'GAVE UP'],
			[mins + ' min', 'CONNECT TIME'],
			[state.mode.toUpperCase(), 'MODE']
		].forEach(function (s) {
			stats.appendChild(el('div', 'stat', '<div class="v">' + esc(s[0]) + '</div><div class="k">' + s[1] + '</div>'));
		});
		PARTS.forEach(function (p) {
			var b = state.blocks[p.id];
			var f = b.ids.filter(function (id) { return !b.fails[id] && !(b.given && b.given[id]); }).length;
			var s = el('div', 'stat', '<div class="v" style="color:' + p.color + '">' + f + '/' + b.ids.length +
				'</div><div class="k">' + p.name + ' FIRST TRY</div>');
			perPart.appendChild(s);
		});

		var lines = [
			'$ curl -v http://localhost:8080/defence',
			'*   Trying 127.0.0.1:8080...',
			'* Connected to localhost (127.0.0.1) port 8080',
			'> GET /defence HTTP/1.1',
			'> Host: localhost:8080',
			'>',
			'< HTTP/1.1 200 OK',
			'< Server: webserv',
			'< Connection: keep-alive',
			'<',
			'all 5 blocks linked. you are ready for the defence.'
		];
		typeLines($('final-log'), lines);
	}

	var typing = null;
	function typeLines(box, lines) {
		if (typing) clearInterval(typing);
		box.textContent = '';
		var i = 0;
		typing = setInterval(function () {
			if (i >= lines.length) { clearInterval(typing); typing = null; return; }
			box.textContent += lines[i++] + '\n';
		}, 180);
	}

	/* ---------- a block ---------- */

	var openPart = null;

	function openBlock(pid) {
		if (blockDone(pid)) {
			toast(part(pid).name + ' already linked');
			return;
		}
		openPart = pid;
		var p = part(pid);
		var scr = $('screen-block');
		scr.style.setProperty('--c', p.color);
		$('block-title').innerHTML = '<span style="color:' + p.color + '">' + p.name + '</span> <span class="dim">' + esc(p.full) + '</span>';
		show('block');
		nextQuestion();
	}

	function drawPips() {
		var b = state.blocks[openPart];
		var box = $('pips');
		box.innerHTML = '';
		for (var i = 0; i < b.ids.length; i++)
			box.appendChild(el('div', 'pip' + (i < b.done.length ? ' on' : '')));
		var retry = 0;
		b.queue.forEach(function (id) { if (b.fails[id]) retry++; });
		$('block-retry').textContent = retry ? retry + ' to retransmit' : '';
	}

	function nextQuestion() {
		var b = state.blocks[openPart];
		drawPips();
		if (b.queue.length === 0) {
			var pid = openPart;
			toast(part(pid).name + ' linked');
			openPart = null;
			showHub(pid);
			return;
		}
		answered = false;
		renderQuestion(byId[b.queue[0]], b.fails[b.queue[0]] || 0);
	}

	function record(result) {
		var b = state.blocks[openPart];
		var id = b.queue.shift();
		b.attempts++;
		if (result === 'given') {
			b.given = b.given || {};
			b.given[id] = 1;
			b.done.push(id);
		} else if (result) {
			b.done.push(id);
		} else {
			b.fails[id] = (b.fails[id] || 0) + 1;
			b.queue.push(id);
		}
		answered = true;
		save();
		drawPips();
	}

	/* ---------- rendering a question ---------- */

	function renderQuestion(q, fails) {
		var card = $('card');
		card.innerHTML = '';
		card.style.animation = 'none';
		void card.offsetWidth;
		card.style.animation = '';

		var head = el('div');
		head.appendChild(el('span', 'qtype', TYPE_LABEL[q.type] || q.type.toUpperCase()));
		if (fails) head.appendChild(el('span', 'qtype retry-tag', 'RETRY #' + fails));
		card.appendChild(head);
		card.appendChild(el('p', 'qtext', fmt(q.q)));
		if (q.code) card.appendChild(el('pre', 'snippet', esc(q.code)));

		var body = el('div');
		card.appendChild(body);
		var fb = el('div');
		card.appendChild(fb);
		var actions = el('div', 'actions');
		card.appendChild(actions);
		current = { q: q, body: body, actions: actions, fb: fb, submit: null, next: null, keys: {}, reveal: null };

		var give = el('button', 'btn ghost give-up', 'give up');
		give.title = 'show the answer; the question counts as passed';
		give.addEventListener('click', giveUp);
		actions.appendChild(give);

		if (q.type === 'single' || q.type === 'odd') renderSingle(q);
		else if (q.type === 'multi') renderMulti(q);
		else if (q.type === 'match') renderMatch(q);
		else if (q.type === 'order') renderOrder(q);

		var help = q.type === 'single' || q.type === 'odd' ? 'keys: 1-' + q.options.length + ' answer, enter next'
			: q.type === 'multi' ? 'keys: 1-' + q.options.length + ' toggle, enter check'
			: q.type === 'order' ? 'drag the rows or use the arrows, enter check'
			: 'click one on the left, then its partner on the right';
		card.appendChild(el('div', 'keys-help', help));
	}

	function optionButton(text, i) {
		var b = el('button', 'opt', '<span class="key">' + (i + 1) + '</span><span>' + fmt(text) + '</span>');
		return b;
	}

	function giveUp() {
		if (answered) return;
		current.reveal();
		feedback('given');
	}

	function feedback(ok, extra) {
		var q = current.q;
		var fb = current.fb;
		if (ok === 'given') {
			fb.className = 'feedback given';
			fb.innerHTML = '<div class="fb-head">ANSWER &#9656; counted as passed</div><div>' + fmt(q.explain || '') + '</div>';
		} else if (ok) {
			fb.className = 'feedback ok';
			fb.innerHTML = '<div class="fb-head">OK &#10003; correct</div><div>' + fmt(q.explain || '') + '</div>';
		} else {
			fb.className = 'feedback bad';
			fb.innerHTML = '<div class="fb-head">KO &#10007; not quite' + (extra ? ' - ' + esc(extra) : '') + '</div>' +
				'<div class="fb-hint">hint: ' + fmt(q.hint || 'think about which module owns this.') + '</div>' +
				'<div class="dim" style="margin-top:6px;font-size:12px">This question comes back later in the block.</div>';
		}
		current.actions.innerHTML = '';
		var next = el('button', 'btn', 'next &#9656;');
		next.addEventListener('click', nextQuestion);
		current.actions.appendChild(next);
		current.next = next;
		next.focus();
		record(ok);
	}

	function renderSingle(q) {
		var order = shuffle(range(q.options.length));
		var box = el('div', 'options');
		current.body.appendChild(box);
		var buttons = [];
		order.forEach(function (oi, i) {
			var b = optionButton(q.options[oi], i);
			b.addEventListener('click', function () {
				if (answered) return;
				buttons.forEach(function (x) { x.disabled = true; });
				var ok = oi === q.answer;
				b.classList.add(ok ? 'right' : 'wrong');
				feedback(ok);
			});
			buttons.push(b);
			current.keys[i + 1] = b;
			box.appendChild(b);
		});
		current.reveal = function () {
			buttons.forEach(function (x, i) {
				x.disabled = true;
				if (order[i] === q.answer) x.classList.add('right');
			});
		};
	}

	function renderMulti(q) {
		var order = shuffle(range(q.options.length));
		var box = el('div', 'options');
		current.body.appendChild(box);
		var chosen = {};
		var buttons = [];
		order.forEach(function (oi, i) {
			var b = optionButton(q.options[oi], i);
			b.addEventListener('click', function () {
				if (answered) return;
				chosen[oi] = !chosen[oi];
				b.classList.toggle('selected', chosen[oi]);
			});
			buttons.push([b, oi]);
			current.keys[i + 1] = b;
			box.appendChild(b);
		});
		current.reveal = function () {
			buttons.forEach(function (x) {
				x[0].disabled = true;
				x[0].classList.remove('selected');
				if (q.answer.indexOf(x[1]) >= 0) x[0].classList.add('right');
			});
		};
		var check = el('button', 'btn', 'check');
		check.addEventListener('click', function () {
			if (answered) return;
			var wrongPicks = 0, missed = 0;
			buttons.forEach(function (x) {
				var should = q.answer.indexOf(x[1]) >= 0;
				x[0].disabled = true;
				if (chosen[x[1]] && !should) wrongPicks++;
				if (!chosen[x[1]] && should) missed++;
			});
			var ok = !wrongPicks && !missed;
			if (ok) buttons.forEach(function (x) { if (chosen[x[1]]) x[0].classList.add('right'); });
			else buttons.forEach(function (x) { if (chosen[x[1]]) x[0].classList.add('selected'); });
			var parts = [];
			if (wrongPicks) parts.push(wrongPicks + ' wrong pick' + (wrongPicks > 1 ? 's' : ''));
			if (missed) parts.push(missed + ' missing');
			feedback(ok, parts.join(', '));
		});
		current.actions.appendChild(check);
		current.submit = check;
	}

	function renderMatch(q) {
		var n = q.pairs.length;
		var rightOrder = shuffle(range(n));
		var assign = {};		// left index -> right index
		var selLeft = -1, selRight = -1;
		var wrap = el('div', 'match');
		var lc = el('div', 'match-col', '<h4>' + esc(q.left || 'THIS') + '</h4>');
		var rc = el('div', 'match-col', '<h4>' + esc(q.right || 'GOES WITH') + '</h4>');
		wrap.appendChild(lc);
		wrap.appendChild(rc);
		current.body.appendChild(wrap);
		var lbtn = [], rbtn = [];
		var check = el('button', 'btn', 'check');
		check.disabled = true;

		function leftOf(ri) {
			for (var k in assign) if (assign[k] === ri) return +k;
			return -1;
		}

		function paint() {
			lbtn.forEach(function (b, li) {
				var tag = b.querySelector('.tag');
				var has = assign[li] !== undefined;
				tag.className = 'tag' + (has ? '' : ' empty');
				tag.style.background = has ? TAG_COLORS[li % TAG_COLORS.length] : '';
				tag.textContent = has ? (li + 1) : '';
				b.classList.toggle('selected', li === selLeft);
			});
			rbtn.forEach(function (b, ri) {
				var tag = b.querySelector('.tag');
				var li = leftOf(ri);
				tag.className = 'tag' + (li < 0 ? ' empty' : '');
				tag.style.background = li < 0 ? '' : TAG_COLORS[li % TAG_COLORS.length];
				tag.textContent = li < 0 ? '' : (li + 1);
				b.classList.toggle('selected', ri === selRight);
			});
			check.disabled = Object.keys(assign).length !== n;
		}

		function link() {
			if (selLeft < 0 || selRight < 0) return;
			var prev = leftOf(selRight);
			if (prev >= 0) delete assign[prev];
			assign[selLeft] = selRight;
			selLeft = selRight = -1;
		}

		for (var i = 0; i < n; i++) {
			(function (li) {
				var b = el('button', 'opt', '<span class="tag empty"></span><span>' + fmt(q.pairs[li][0]) + '</span>');
				b.addEventListener('click', function () {
					if (answered) return;
					selLeft = selLeft === li ? -1 : li;
					link();
					paint();
				});
				lbtn.push(b);
				lc.appendChild(b);
			})(i);
		}
		rightOrder.forEach(function (pi) {
			var b = el('button', 'opt', '<span class="tag empty"></span><span>' + fmt(q.pairs[pi][1]) + '</span>');
			var ri = rbtn.length;
			b.addEventListener('click', function () {
				if (answered) return;
				selRight = selRight === ri ? -1 : ri;
				link();
				paint();
			});
			rbtn.push(b);
			b._pair = pi;
			rc.appendChild(b);
		});
		paint();

		current.reveal = function () {
			var used = {};
			assign = {};
			for (var li = 0; li < n; li++) {
				for (var ri = 0; ri < rbtn.length; ri++) {
					if (!used[ri] && q.pairs[rbtn[ri]._pair][1] === q.pairs[li][1]) {
						used[ri] = true;
						assign[li] = ri;
						break;
					}
				}
			}
			selLeft = selRight = -1;
			paint();
			lbtn.concat(rbtn).forEach(function (b) { b.disabled = true; });
			lbtn.forEach(function (b) { b.classList.add('right'); });
		};

		check.addEventListener('click', function () {
			if (answered) return;
			var good = 0;
			for (var li = 0; li < n; li++) {
				// compare texts: several left items may share the same right answer
				var ok = q.pairs[rbtn[assign[li]]._pair][1] === q.pairs[li][1];
				if (ok) good++;
				lbtn[li].classList.add(ok ? 'right' : 'wrong');
			}
			lbtn.concat(rbtn).forEach(function (b) { b.disabled = true; b.classList.remove('selected'); });
			feedback(good === n, good + '/' + n + ' pairs right');
		});
		current.actions.appendChild(check);
		current.submit = check;
	}

	function renderOrder(q) {
		var n = q.items.length;
		var order = shuffle(range(n));
		var tries = 0;
		while (n > 1 && order.join() === range(n).join() && tries++ < 10) order = shuffle(range(n));
		var list = el('ol', 'order');
		current.body.appendChild(list);
		var dragging = null;

		function renumber() {
			Array.prototype.forEach.call(list.children, function (li, i) {
				li.querySelector('.num').textContent = i + 1;
			});
		}

		order.forEach(function (oi) {
			var li = el('li', '', '<span class="grip">&#8942;&#8942;</span><span class="num"></span>' +
				'<span class="txt">' + fmt(q.items[oi]) + '</span>');
			li._idx = oi;
			li.draggable = true;
			var up = el('button', 'mv', '&#9650;');
			var down = el('button', 'mv', '&#9660;');
			up.title = 'move up';
			down.title = 'move down';
			up.addEventListener('click', function () {
				if (answered || !li.previousElementSibling) return;
				list.insertBefore(li, li.previousElementSibling);
				renumber();
			});
			down.addEventListener('click', function () {
				if (answered || !li.nextElementSibling) return;
				list.insertBefore(li.nextElementSibling, li);
				renumber();
			});
			li.appendChild(up);
			li.appendChild(down);
			li.addEventListener('dragstart', function (e) {
				if (answered) { e.preventDefault(); return; }
				dragging = li;
				li.classList.add('dragging');
				e.dataTransfer.effectAllowed = 'move';
				e.dataTransfer.setData('text/plain', '');
			});
			li.addEventListener('dragend', function () {
				li.classList.remove('dragging');
				dragging = null;
				renumber();
			});
			list.appendChild(li);
		});
		list.addEventListener('dragover', function (e) {
			if (!dragging) return;
			e.preventDefault();
			var after = null;
			var rows = Array.prototype.filter.call(list.children, function (c) { return c !== dragging; });
			for (var i = 0; i < rows.length; i++) {
				var r = rows[i].getBoundingClientRect();
				if (e.clientY < r.top + r.height / 2) { after = rows[i]; break; }
			}
			if (after) list.insertBefore(dragging, after);
			else list.appendChild(dragging);
			renumber();
		});
		renumber();

		current.reveal = function () {
			Array.prototype.slice.call(list.children)
				.sort(function (a, b) { return a._idx - b._idx; })
				.forEach(function (li) {
					list.appendChild(li);
					li.draggable = false;
					li.classList.add('right');
					li.querySelectorAll('.mv').forEach(function (b) { b.disabled = true; });
				});
			list.classList.add('locked');
			renumber();
		};

		var check = el('button', 'btn', 'check');
		check.addEventListener('click', function () {
			if (answered) return;
			var good = 0;
			Array.prototype.forEach.call(list.children, function (li, i) {
				li.draggable = false;
				var ok = li._idx === i;
				if (ok) good++;
				li.querySelectorAll('.mv').forEach(function (b) { b.disabled = true; });
			});
			list.classList.add('locked');
			var ok = good === n;
			if (ok) Array.prototype.forEach.call(list.children, function (li) { li.classList.add('right'); });
			feedback(ok, good + '/' + n + ' in the right place');
		});
		current.actions.appendChild(check);
		current.submit = check;
	}

	/* ---------- misc ---------- */

	function toast(text) {
		var t = el('div', 'toast', esc(text));
		document.body.appendChild(t);
		setTimeout(function () { t.remove(); }, 2700);
	}

	document.addEventListener('keydown', function (e) {
		if ($('screen-block').classList.contains('hidden') || !current) return;
		if (e.key === 'Enter') {
			if (answered && current.next) { e.preventDefault(); current.next.click(); }
			else if (!answered && current.submit && !current.submit.disabled) { e.preventDefault(); current.submit.click(); }
			return;
		}
		if (!answered && current.keys[e.key]) current.keys[e.key].click();
	});

	function start(mode) {
		newGame(mode);
		showHub(false);
	}

	function init() {
		indexBank();
		document.querySelectorAll('.mode-card').forEach(function (b) {
			b.addEventListener('click', function () { start(b.getAttribute('data-mode')); });
		});
		$('btn-hub').addEventListener('click', function () { openPart = null; showHub(false); });
		$('btn-quit').addEventListener('click', showStart);
		$('btn-again').addEventListener('click', function () { start(state.mode); });
		$('btn-switch').addEventListener('click', function () { start(state.mode === 'basic' ? 'advanced' : 'basic'); });
		showStart();
	}

	init();
})();
