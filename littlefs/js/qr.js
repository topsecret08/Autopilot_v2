// Автономный QR-энкодер (байтовый режим, V1-4, ECC L).
// Извлечён из C:\Projects\3\automatika_ui_v3.html (L476-776).
// Публичный API: QR.encode(text) -> number[][] (0/1), QR.capacity=78.
// Ошибка при превышении 78 UTF-8 байт.

(function (root) {
  'use strict';

  var TOTAL = { 1: 26, 2: 44, 3: 70, 4: 100 };
  var ECC = { 1: 7, 2: 10, 3: 15, 4: 20 };
  var DATA = { 1: 19, 2: 34, 3: 55, 4: 80 };
  var ALIGN = { 1: [], 2: [6, 18], 3: [6, 22], 4: [6, 26] };

  var EXP = new Uint8Array(512);
  var LOG = new Uint8Array(256);
  (function () {
    var x = 1;
    for (var i = 0; i < 255; i++) {
      EXP[i] = x;
      LOG[x] = i;
      x <<= 1;
      if (x & 0x100) x ^= 0x11d;
    }
    for (var j = 255; j < 512; j++) EXP[j] = EXP[j - 255];
  })();

  function mul(a, b) { return (a && b) ? EXP[LOG[a] + LOG[b]] : 0; }

  function polyMul(a, b) {
    var r = new Array(a.length + b.length - 1).fill(0);
    for (var i = 0; i < a.length; i++) {
      if (!a[i]) continue;
      for (var j = 0; j < b.length; j++) r[i + j] ^= mul(a[i], b[j]);
    }
    return r;
  }

  function generator(n) {
    var g = [1];
    for (var i = 0; i < n; i++) g = polyMul(g, [1, EXP[i]]);
    return g;
  }

  function rsEncode(bytes, ecLen) {
    var g = generator(ecLen);
    var res = new Array(ecLen).fill(0);
    for (var k = 0; k < bytes.length; k++) {
      var factor = bytes[k] ^ res[0];
      res.shift();
      res.push(0);
      if (factor) {
        for (var i = 0; i < ecLen; i++) res[i] ^= mul(g[i + 1], factor);
      }
    }
    return res;
  }

  function utf8Bytes(str) {
    if (typeof TextEncoder !== 'undefined') return Array.from(new TextEncoder().encode(str));
    var out = [];
    for (var i = 0; i < str.length; i++) {
      var c = str.charCodeAt(i);
      if (c < 0x80) out.push(c);
      else if (c < 0x800) out.push(0xc0 | (c >> 6), 0x80 | (c & 63));
      else out.push(0xe0 | (c >> 12), 0x80 | ((c >> 6) & 63), 0x80 | (c & 63));
    }
    return out;
  }

  function pickVersion(len) {
    for (var v = 1; v <= 4; v++) if (len <= DATA[v] - 2) return v; // 2 байта под mode+length
    return 0;
  }

  function buildCodewords(payload, version) {
    var bits = [];
    function push(val, n) { for (var i = n - 1; i >= 0; i--) bits.push((val >> i) & 1); }
    push(4, 4);                 // byte mode
    push(payload.length, 8);    // 8-битная длина для версий 1..9
    for (var i = 0; i < payload.length; i++) push(payload[i], 8);

    var capacity = DATA[version] * 8;
    var term = Math.min(4, capacity - bits.length);
    for (var t = 0; t < term; t++) bits.push(0);
    while (bits.length % 8) bits.push(0);

    var data = [];
    for (var b = 0; b < bits.length; b += 8) {
      var v = 0;
      for (var k = 0; k < 8; k++) v = (v << 1) | bits[b + k];
      data.push(v);
    }
    var pad = [0xec, 0x11], p = 0;
    while (data.length < DATA[version]) data.push(pad[p++ % 2]);

    return data.concat(rsEncode(data, ECC[version]));
  }

  function makeMatrix(version) {
    var size = 17 + version * 4;
    var m = [], fn = [];
    for (var r = 0; r < size; r++) {
      m.push(new Array(size).fill(0));
      fn.push(new Array(size).fill(false));
    }
    function set(r, c, val) { m[r][c] = val; fn[r][c] = true; }

    function finder(r0, c0) {
      for (var dr = -1; dr <= 7; dr++) {
        for (var dc = -1; dc <= 7; dc++) {
          var r = r0 + dr, c = c0 + dc;
          if (r < 0 || r >= size || c < 0 || c >= size) continue;
          var inside = dr >= 0 && dr <= 6 && dc >= 0 && dc <= 6;
          var dark = inside && (dr === 0 || dr === 6 || dc === 0 || dc === 6 ||
            (dr >= 2 && dr <= 4 && dc >= 2 && dc <= 4));
          set(r, c, dark ? 1 : 0);
        }
      }
    }
    finder(0, 0); finder(0, size - 7); finder(size - 7, 0);

    for (var i = 8; i < size - 8; i++) {
      set(6, i, i % 2 === 0 ? 1 : 0);
      set(i, 6, i % 2 === 0 ? 1 : 0);
    }

    var centers = ALIGN[version];
    for (var a = 0; a < centers.length; a++) {
      for (var b = 0; b < centers.length; b++) {
        var ar = centers[a], ac = centers[b];
        if ((ar < 9 && ac < 9) || (ar < 9 && ac > size - 10) || (ar > size - 10 && ac < 9)) continue;
        for (var dr2 = -2; dr2 <= 2; dr2++) {
          for (var dc2 = -2; dc2 <= 2; dc2++) {
            var dark2 = Math.max(Math.abs(dr2), Math.abs(dc2)) !== 1;
            set(ar + dr2, ac + dc2, dark2 ? 1 : 0);
          }
        }
      }
    }

    set(size - 8, 8, 1); // dark module

    // Резерв под формат: (8, 0..8), (0..8, 8), (8, size-8..size-1), (size-7..size-1, 8)
    for (var c1 = 0; c1 <= 8; c1++) { if (!fn[8][c1]) set(8, c1, 0); }
    for (var r1 = 0; r1 <= 8; r1++) { if (!fn[r1][8]) set(r1, 8, 0); }
    for (var c2 = size - 8; c2 < size; c2++) { if (!fn[8][c2]) set(8, c2, 0); }
    for (var r2 = size - 7; r2 < size; r2++) { if (!fn[r2][8]) set(r2, 8, 0); }

    return { m: m, fn: fn, size: size };
  }

  function placeData(matrix, codewords, version) {
    var size = matrix.size, m = matrix.m, fn = matrix.fn;
    var bits = [];
    for (var i = 0; i < codewords.length; i++) {
      for (var b = 7; b >= 0; b--) bits.push((codewords[i] >> b) & 1);
    }
    var idx = 0, up = true;
    for (var col = size - 1; col > 0; col -= 2) {
      if (col === 6) col--;
      for (var k = 0; k < size; k++) {
        var row = up ? size - 1 - k : k;
        for (var d = 0; d < 2; d++) {
          var c = col - d;
          if (fn[row][c]) continue;
          m[row][c] = idx < bits.length ? bits[idx++] : 0;
        }
      }
      up = !up;
    }
  }

  function maskFn(id) {
    switch (id) {
      case 0: return function (r, c) { return (r + c) % 2 === 0; };
      case 1: return function (r) { return r % 2 === 0; };
      case 2: return function (r, c) { return c % 3 === 0; };
      case 3: return function (r, c) { return (r + c) % 3 === 0; };
      case 4: return function (r, c) { return (Math.floor(r / 2) + Math.floor(c / 3)) % 2 === 0; };
      case 5: return function (r, c) { return ((r * c) % 2) + ((r * c) % 3) === 0; };
      case 6: return function (r, c) { return (((r * c) % 2) + ((r * c) % 3)) % 2 === 0; };
      default: return function (r, c) { return (((r + c) % 2) + ((r * c) % 3)) % 2 === 0; };
    }
  }

  var FORMAT_POS = [
    // [row, col] — первый экземпляр (вокруг верхнего левого поисковика)
    [8, 0], [8, 1], [8, 2], [8, 3], [8, 4], [8, 5], [8, 7], [8, 8],
    [7, 8], [5, 8], [4, 8], [3, 8], [2, 8], [1, 8], [0, 8]
  ];
  var FORMAT_POS2 = [
    [sizeRow => sizeRow - 1, 8], [sizeRow => sizeRow - 2, 8], [sizeRow => sizeRow - 3, 8],
    [sizeRow => sizeRow - 4, 8], [sizeRow => sizeRow - 5, 8], [sizeRow => sizeRow - 6, 8], [sizeRow => sizeRow - 7, 8],
    [8, sizeCol => sizeCol - 8], [8, sizeCol => sizeCol - 7], [8, sizeCol => sizeCol - 6],
    [8, sizeCol => sizeCol - 5], [8, sizeCol => sizeCol - 4], [8, sizeCol => sizeCol - 3],
    [8, sizeCol => sizeCol - 2], [8, sizeCol => sizeCol - 1]
  ];

  function formatBits(mask) {
    var data = (1 << 3) | mask; // уровень L = 01
    var rem = data << 10;
    for (var i = 14; i >= 10; i--) if ((rem >> i) & 1) rem ^= 0x537 << (i - 10);
    return ((data << 10) | rem) ^ 0x5412;
  }

  function applyFormat(matrix, mask) {
    var size = matrix.size, m = matrix.m, bits = formatBits(mask);
    for (var i = 0; i < 15; i++) {
      var bit = (bits >> (14 - i)) & 1;
      var p = FORMAT_POS[i];
      m[p[0]][p[1]] = bit;
      var q = FORMAT_POS2[i];
      var r = typeof q[0] === 'function' ? q[0](size) : q[0];
      var c = typeof q[1] === 'function' ? q[1](size) : q[1];
      m[r][c] = bit;
    }
  }

  function penalty(m) {
    var size = m.length, score = 0, r, c, run, dark = 0;

    for (r = 0; r < size; r++) {
      run = 1;
      for (c = 1; c < size; c++) {
        if (m[r][c] === m[r][c - 1]) { run++; if (run === 5) score += 3; else if (run > 5) score++; }
        else run = 1;
      }
    }
    for (c = 0; c < size; c++) {
      run = 1;
      for (r = 1; r < size; r++) {
        if (m[r][c] === m[r - 1][c]) { run++; if (run === 5) score += 3; else if (run > 5) score++; }
        else run = 1;
      }
    }
    for (r = 0; r < size - 1; r++) {
      for (c = 0; c < size - 1; c++) {
        var v = m[r][c];
        if (v === m[r][c + 1] && v === m[r + 1][c] && v === m[r + 1][c + 1]) score += 3;
      }
    }
    var pat = [1, 0, 1, 1, 1, 0, 1];
    function patternAt(get, i) {
      for (var k = 0; k < 7; k++) if (get(i + k) !== pat[k]) return false;
      return true;
    }
    for (r = 0; r < size; r++) {
      for (c = 0; c <= size - 7; c++) {
        if (patternAt(function (i) { return m[r][i]; }, c)) {
          var beforeClear = true, afterClear = true;
          for (var k1 = 1; k1 <= 4; k1++) {
            if (c - k1 >= 0 && m[r][c - k1] === 1) beforeClear = false;
            if (c + 6 + k1 < size && m[r][c + 6 + k1] === 1) afterClear = false;
          }
          if (beforeClear || afterClear) score += 40;
        }
      }
    }
    for (c = 0; c < size; c++) {
      for (r = 0; r <= size - 7; r++) {
        if (patternAt(function (i) { return m[i][c]; }, r)) {
          var beforeClearV = true, afterClearV = true;
          for (var k2 = 1; k2 <= 4; k2++) {
            if (r - k2 >= 0 && m[r - k2][c] === 1) beforeClearV = false;
            if (r + 6 + k2 < size && m[r + 6 + k2][c] === 1) afterClearV = false;
          }
          if (beforeClearV || afterClearV) score += 40;
        }
      }
    }
    for (r = 0; r < size; r++) for (c = 0; c < size; c++) dark += m[r][c];
    var ratio = Math.abs(dark / (size * size) * 100 - 50);
    score += Math.floor(ratio / 5) * 10;
    return score;
  }

  function encode(text) {
    var payload = utf8Bytes(String(text));
    var version = pickVersion(payload.length);
    if (!version) throw new Error('QR: слишком длинный текст (максимум 78 байт)');
    var wordCount = DATA[version] + ECC[version];
    if (wordCount !== TOTAL[version]) throw new Error('QR: таблица версий');

    var codewords = buildCodewords(payload, version);
    var base = makeMatrix(version);
    placeData(base, codewords, version);

    var best = null, bestScore = Infinity;
    for (var mask = 0; mask < 8; mask++) {
      var copy = { size: base.size, m: base.m.map(function (row) { return row.slice(); }), fn: base.fn };
      var f = maskFn(mask);
      for (var r = 0; r < copy.size; r++) {
        for (var c = 0; c < copy.size; c++) {
          if (!base.fn[r][c] && f(r, c)) copy.m[r][c] ^= 1;
        }
      }
      applyFormat(copy, mask);
      var score = penalty(copy.m);
      if (score < bestScore) { bestScore = score; best = copy.m; }
    }
    return best;
  }

  root.QR = { encode: encode, capacity: 78 };
  if (typeof module !== 'undefined' && module.exports) module.exports = root.QR;
})(typeof window !== 'undefined' ? window : globalThis);
