// webgl_prelude.js (27, WebGL in Blackcomb): the WebGL a page's scripts see, over user/webgl.c's __gl calls. Built into
// user/webgl_prelude.h by tools/gen/js2c.py, and only read when a page first asks for a canvas's "webgl". The state a
// page sets is kept here in two blocks of numbers, I and F, laid out as webgl.c's enum lays them out, and handed over
// whole at each draw: setting state costs no call, and getParameter reads it back.
(function (D, warn) {
  "use strict";
  const K = { DEPTH_BUFFER_BIT: 256, STENCIL_BUFFER_BIT: 1024, COLOR_BUFFER_BIT: 16384, POINTS: 0, LINES: 1, LINE_LOOP: 2, LINE_STRIP: 3, TRIANGLES: 4, TRIANGLE_STRIP: 5, TRIANGLE_FAN: 6,
    ZERO: 0, ONE: 1, SRC_COLOR: 768, ONE_MINUS_SRC_COLOR: 769, SRC_ALPHA: 770, ONE_MINUS_SRC_ALPHA: 771, DST_ALPHA: 772, ONE_MINUS_DST_ALPHA: 773, DST_COLOR: 774, ONE_MINUS_DST_COLOR: 775, SRC_ALPHA_SATURATE: 776,
    FUNC_ADD: 32774, BLEND_EQUATION: 32777, BLEND_EQUATION_RGB: 32777, BLEND_EQUATION_ALPHA: 34877, FUNC_SUBTRACT: 32778, FUNC_REVERSE_SUBTRACT: 32779, BLEND_DST_RGB: 32968, BLEND_SRC_RGB: 32969, BLEND_DST_ALPHA: 32970, BLEND_SRC_ALPHA: 32971,
    CONSTANT_COLOR: 32769, ONE_MINUS_CONSTANT_COLOR: 32770, CONSTANT_ALPHA: 32771, ONE_MINUS_CONSTANT_ALPHA: 32772, BLEND_COLOR: 32773, ARRAY_BUFFER: 34962, ELEMENT_ARRAY_BUFFER: 34963, ARRAY_BUFFER_BINDING: 34964, ELEMENT_ARRAY_BUFFER_BINDING: 34965,
    STREAM_DRAW: 35040, STATIC_DRAW: 35044, DYNAMIC_DRAW: 35048, BUFFER_SIZE: 34660, BUFFER_USAGE: 34661, CURRENT_VERTEX_ATTRIB: 34342, FRONT: 1028, BACK: 1029, FRONT_AND_BACK: 1032, CULL_FACE: 2884, BLEND: 3042, DITHER: 3024, STENCIL_TEST: 2960, DEPTH_TEST: 2929, SCISSOR_TEST: 3089, POLYGON_OFFSET_FILL: 32823, SAMPLE_ALPHA_TO_COVERAGE: 32926, SAMPLE_COVERAGE: 32928,
    NO_ERROR: 0, INVALID_ENUM: 1280, INVALID_VALUE: 1281, INVALID_OPERATION: 1282, OUT_OF_MEMORY: 1285, CW: 2304, CCW: 2305, LINE_WIDTH: 2849, ALIASED_POINT_SIZE_RANGE: 33901, ALIASED_LINE_WIDTH_RANGE: 33902, CULL_FACE_MODE: 2885, FRONT_FACE: 2886, DEPTH_RANGE: 2928, DEPTH_WRITEMASK: 2930, DEPTH_CLEAR_VALUE: 2931, DEPTH_FUNC: 2932,
    STENCIL_CLEAR_VALUE: 2961, STENCIL_FUNC: 2962, STENCIL_FAIL: 2964, STENCIL_PASS_DEPTH_FAIL: 2965, STENCIL_PASS_DEPTH_PASS: 2966, STENCIL_REF: 2967, STENCIL_VALUE_MASK: 2963, STENCIL_WRITEMASK: 2968, VIEWPORT: 2978, SCISSOR_BOX: 3088, COLOR_CLEAR_VALUE: 3106, COLOR_WRITEMASK: 3107, UNPACK_ALIGNMENT: 3317, PACK_ALIGNMENT: 3333,
    MAX_TEXTURE_SIZE: 3379, MAX_VIEWPORT_DIMS: 3386, SUBPIXEL_BITS: 3408, RED_BITS: 3410, GREEN_BITS: 3411, BLUE_BITS: 3412, ALPHA_BITS: 3413, DEPTH_BITS: 3414, STENCIL_BITS: 3415, POLYGON_OFFSET_UNITS: 10752, POLYGON_OFFSET_FACTOR: 32824, TEXTURE_BINDING_2D: 32873, SAMPLE_BUFFERS: 32936, SAMPLES: 32937, COMPRESSED_TEXTURE_FORMATS: 34467,
    DONT_CARE: 4352, FASTEST: 4353, NICEST: 4354, GENERATE_MIPMAP_HINT: 33170, BYTE: 5120, UNSIGNED_BYTE: 5121, SHORT: 5122, UNSIGNED_SHORT: 5123, INT: 5124, UNSIGNED_INT: 5125, FLOAT: 5126, DEPTH_COMPONENT: 6402, ALPHA: 6406, RGB: 6407, RGBA: 6408, LUMINANCE: 6409, LUMINANCE_ALPHA: 6410, UNSIGNED_SHORT_4_4_4_4: 32819, UNSIGNED_SHORT_5_5_5_1: 32820, UNSIGNED_SHORT_5_6_5: 33635,
    FRAGMENT_SHADER: 35632, VERTEX_SHADER: 35633, MAX_VERTEX_ATTRIBS: 34921, MAX_VERTEX_UNIFORM_VECTORS: 36347, MAX_VARYING_VECTORS: 36348, MAX_COMBINED_TEXTURE_IMAGE_UNITS: 35661, MAX_VERTEX_TEXTURE_IMAGE_UNITS: 35660, MAX_TEXTURE_IMAGE_UNITS: 34930, MAX_FRAGMENT_UNIFORM_VECTORS: 36349, SHADER_TYPE: 35663, DELETE_STATUS: 35712, LINK_STATUS: 35714, VALIDATE_STATUS: 35715, ATTACHED_SHADERS: 35717, ACTIVE_UNIFORMS: 35718, ACTIVE_ATTRIBUTES: 35721, SHADING_LANGUAGE_VERSION: 35724, CURRENT_PROGRAM: 35725, COMPILE_STATUS: 35713,
    NEVER: 512, LESS: 513, EQUAL: 514, LEQUAL: 515, GREATER: 516, NOTEQUAL: 517, GEQUAL: 518, ALWAYS: 519, KEEP: 7680, REPLACE: 7681, INCR: 7682, DECR: 7683, INVERT: 5386, INCR_WRAP: 34055, DECR_WRAP: 34056, VENDOR: 7936, RENDERER: 7937, VERSION: 7938, NEAREST: 9728, LINEAR: 9729, NEAREST_MIPMAP_NEAREST: 9984, LINEAR_MIPMAP_NEAREST: 9985, NEAREST_MIPMAP_LINEAR: 9986, LINEAR_MIPMAP_LINEAR: 9987,
    TEXTURE_MAG_FILTER: 10240, TEXTURE_MIN_FILTER: 10241, TEXTURE_WRAP_S: 10242, TEXTURE_WRAP_T: 10243, TEXTURE_2D: 3553, TEXTURE: 5890, TEXTURE_CUBE_MAP: 34067, TEXTURE_BINDING_CUBE_MAP: 34068, TEXTURE_CUBE_MAP_POSITIVE_X: 34069, TEXTURE_CUBE_MAP_NEGATIVE_X: 34070, TEXTURE_CUBE_MAP_POSITIVE_Y: 34071, TEXTURE_CUBE_MAP_NEGATIVE_Y: 34072, TEXTURE_CUBE_MAP_POSITIVE_Z: 34073, TEXTURE_CUBE_MAP_NEGATIVE_Z: 34074, MAX_CUBE_MAP_TEXTURE_SIZE: 34076,
    TEXTURE0: 33984, ACTIVE_TEXTURE: 34016, REPEAT: 10497, CLAMP_TO_EDGE: 33071, MIRRORED_REPEAT: 33648, FLOAT_VEC2: 35664, FLOAT_VEC3: 35665, FLOAT_VEC4: 35666, INT_VEC2: 35667, INT_VEC3: 35668, INT_VEC4: 35669, BOOL: 35670, BOOL_VEC2: 35671, BOOL_VEC3: 35672, BOOL_VEC4: 35673, FLOAT_MAT2: 35674, FLOAT_MAT3: 35675, FLOAT_MAT4: 35676, SAMPLER_2D: 35678, SAMPLER_CUBE: 35680,
    LOW_FLOAT: 36336, MEDIUM_FLOAT: 36337, HIGH_FLOAT: 36338, LOW_INT: 36339, MEDIUM_INT: 36340, HIGH_INT: 36341, FRAMEBUFFER: 36160, RENDERBUFFER: 36161, RGBA4: 32854, RGB5_A1: 32855, RGB565: 36194, DEPTH_COMPONENT16: 33189, STENCIL_INDEX8: 36168, DEPTH_STENCIL: 34041, COLOR_ATTACHMENT0: 36064, DEPTH_ATTACHMENT: 36096, STENCIL_ATTACHMENT: 36128, DEPTH_STENCIL_ATTACHMENT: 33306, NONE: 0,
    FRAMEBUFFER_COMPLETE: 36053, FRAMEBUFFER_INCOMPLETE_ATTACHMENT: 36054, FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT: 36055, FRAMEBUFFER_UNSUPPORTED: 36061, FRAMEBUFFER_BINDING: 36006, RENDERBUFFER_BINDING: 36007, MAX_RENDERBUFFER_SIZE: 34024, UNPACK_FLIP_Y_WEBGL: 37440, UNPACK_PREMULTIPLY_ALPHA_WEBGL: 37441, CONTEXT_LOST_WEBGL: 37442, UNPACK_COLORSPACE_CONVERSION_WEBGL: 37443, BROWSER_DEFAULT_WEBGL: 37444 };
  class Obj { constructor(h) { this.h = h; } }
  class WebGLBuffer extends Obj {} class WebGLTexture extends Obj {} class WebGLProgram extends Obj {} class WebGLShader extends Obj {} class WebGLFramebuffer extends Obj {} class WebGLRenderbuffer extends Obj {} class WebGLUniformLocation {}
  const EN = { [K.CULL_FACE]: 20, [K.BLEND]: 12, [K.DEPTH_TEST]: 9, [K.STENCIL_TEST]: 23, [K.SCISSOR_TEST]: 8, [K.POLYGON_OFFSET_FILL]: 38, [K.SAMPLE_ALPHA_TO_COVERAGE]: 39 };
  const ATT = 160, TEX = 64, set = t => t === K.TEXTURE_2D ? 0 : t === 35866 || t === 32879 ? 2 : 1, faceOf = t => t >= 34069 && t <= 34074 ? t - 34069 : 0;
  const TYPE = { "1,1,1": 5126, "1,2,1": 35664, "1,3,1": 35665, "1,4,1": 35666, "2,1,1": 5124, "2,2,1": 35667, "2,3,1": 35668, "2,4,1": 35669, "3,1,1": 5125, "4,1,1": 35670, "4,2,1": 35671, "4,3,1": 35672, "4,4,1": 35673, "1,2,2": 35674, "1,3,3": 35675, "1,4,4": 35676, "5,1,1": 35678, "6,1,1": 35680, "7,1,1": 35679, "8,1,1": 35682, "9,1,1": 36289 };
  const EXT = { OES_standard_derivatives: { FRAGMENT_SHADER_DERIVATIVE_HINT_OES: 35723 }, OES_element_index_uint: {}, OES_texture_float: {}, OES_texture_float_linear: {}, OES_texture_half_float: { HALF_FLOAT_OES: 36193 }, OES_texture_half_float_linear: {}, EXT_shader_texture_lod: {}, EXT_frag_depth: {},
    EXT_color_buffer_half_float: {}, WEBGL_color_buffer_float: {}, EXT_blend_minmax: { MIN_EXT: 32775, MAX_EXT: 32776 }, WEBGL_depth_texture: { UNSIGNED_INT_24_8_WEBGL: 34042 }, EXT_sRGB: { SRGB_EXT: 35904, SRGB_ALPHA_EXT: 35906, SRGB8_ALPHA8_EXT: 35907 }, WEBGL_lose_context: { loseContext() {}, restoreContext() {} } };
  class WebGLRenderingContext {
    constructor(canvas, w, h, o) {
      this.canvas = canvas; this._o = Object.assign({ alpha: true, depth: true, stencil: false, antialias: true, premultipliedAlpha: true, preserveDrawingBuffer: false, powerPreference: "default", failIfMajorPerformanceCaveat: false, desynchronized: false }, o || {});
      const I = this._I = new Int32Array(288), F = this._F = new Float32Array(80);
      I[10] = 1; I[11] = 513; I[13] = I[15] = 1; I[17] = I[18] = 32774; I[19] = 15; I[21] = 1029; I[22] = 2305;
      for (const b of [24, 31]) { I[b] = 519; I[b + 2] = I[b + 6] = -1; I[b + 3] = I[b + 4] = I[b + 5] = 7680; }
      for (let i = 0; i < 16; i++) { F[16 + i * 4 + 3] = 1; I[ATT + i * 8 + 2] = 4; I[ATT + i * 8 + 3] = 5126; }
      F[8] = F[10] = F[13] = 1; this._unit = 0; this._ab = null; this._vao = this._vao0 = { eb: null, a: I.subarray(ATT, 288) }; this._prog = null; this._fb = null; this._rb = null; this._bound = new Array(96).fill(null); this._up = { 3317: 4, 3333: 4 }; this._err = 0; this._ext = {}; this._avb = new Array(16).fill(null);
      this._size(w, h); I[2] = I[6] = w; I[3] = I[7] = h;
    }
    _size(w, h) { this._w = Math.max(1, w | 0); this._h = Math.max(1, h | 0); this._I[53] = this._c = D.canvas(this._c || 0, this._w, this._h, !!this._o.antialias, !this._o.alpha); if (!this._o.alpha) this._opaque = true; }
    get drawingBufferWidth() { return this._w; } get drawingBufferHeight() { return this._h; }
    getContextAttributes() { return Object.assign({}, this._o); } isContextLost() { return false; } getError() { const e = this._err; this._err = 0; return e; }
    getSupportedExtensions() { return Object.keys(EXT).concat("ANGLE_instanced_arrays", "OES_vertex_array_object", "WEBGL_draw_buffers"); }
    getExtension(n) {
      if (this._ext[n]) return this._ext[n]; const g = this; let e = EXT[n];
      if (n === "ANGLE_instanced_arrays") e = { VERTEX_ATTRIB_ARRAY_DIVISOR_ANGLE: 35070, drawArraysInstancedANGLE: (m, f, c, n) => g._draw(m, f, c, 0, n), drawElementsInstancedANGLE: (m, c, t, o, n) => g._draw(m, o, c, t, n), vertexAttribDivisorANGLE: (i, d) => { g._vao.a[i * 8 + 7] = d; g._sync(); } };
      if (n === "OES_vertex_array_object") e = { VERTEX_ARRAY_BINDING_OES: 34229, createVertexArrayOES: () => g.createVertexArray(), deleteVertexArrayOES() {}, isVertexArrayOES: v => !!v, bindVertexArrayOES: v => g.bindVertexArray(v) };
      if (n === "WEBGL_draw_buffers") { e = { MAX_COLOR_ATTACHMENTS_WEBGL: 36063, MAX_DRAW_BUFFERS_WEBGL: 34852, drawBuffersWEBGL: () => {} }; for (let i = 0; i < 4; i++) { e["COLOR_ATTACHMENT" + i + "_WEBGL"] = 36064 + i; e["DRAW_BUFFER" + i + "_WEBGL"] = 34853 + i; } }
      return e ? (this._ext[n] = e) : null;
    }
    getParameter(p) {
      const I = this._I, F = this._F, b = s => this._bound[s * 32 + this._unit];
      switch (p) {
        case 7936: return "Joshua Tree"; case 7937: return "Blackcomb (software)"; case 7938: return "WebGL 1.0 (Blackcomb)"; case 35724: return "WebGL GLSL ES 1.0 (Blackcomb)"; case 37445: return "Joshua Tree"; case 37446: return "Blackcomb (software)";
        case 3379: case 34076: case 34024: return 4096; case 3386: return new Int32Array([4096, 4096]); case 34921: return 16; case 36347: case 36349: return 1024; case 36348: return 15; case 35661: return 32; case 35660: case 34930: return 16; case 36063: case 34852: return 4; case 32937: return this._fb ? 0 : this._o.antialias ? 4 : 0; case 36183: return 4;
        case 33901: return new Float32Array([1, 1024]); case 33902: return new Float32Array([1, 32]); case 3410: case 3411: case 3412: case 3413: case 3415: return 8; case 3414: return 24; case 3408: return 8; case 34467: return new Uint32Array(0); case 32936: return 1;
        case 2978: return I.slice(0, 4); case 3088: return I.slice(4, 8); case 3106: return F.slice(4, 8); case 32773: return F.slice(0, 4); case 2928: return F.slice(9, 11); case 2931: return F[8]; case 2961: return I[40]; case 2849: return F[13]; case 2930: return !!I[10]; case 2932: return I[11]; case 3107: return [0, 1, 2, 3].map(i => !!(I[19] >> i & 1));
        case 2885: return I[21]; case 2886: return I[22]; case 32969: return I[13]; case 32968: return I[14]; case 32971: return I[15]; case 32970: return I[16]; case 32777: return I[17]; case 34877: return I[18]; case 2962: return I[24]; case 2967: return I[25]; case 2963: return I[26]; case 2968: return I[30]; case 34016: return 33984 + this._unit;
        case 32873: return b(0); case 34068: return b(1); case 34964: return this._ab; case 34965: return this._vao.eb; case 35725: return this._prog; case 36006: return this._fb; case 36007: return this._rb; case 34229: return this._vao === this._vao0 ? null : this._vao;
        case 37440: case 37441: return !!this._up[p]; case 3317: case 3333: return this._up[p]; case 37443: return 37444; case 35723: case 33170: return 4352;
      }
      if (EN[p] !== undefined) return !!I[EN[p]]; return null;
    }
    getShaderPrecisionFormat(s, t) { return t >= 36339 ? { rangeMin: 31, rangeMax: 30, precision: 0 } : { rangeMin: 127, rangeMax: 127, precision: 23 }; }
    hint() {} flush() {} finish() {} sampleCoverage() {} validateProgram() {}
    enable(c) { if (EN[c] !== undefined) this._I[EN[c]] = 1; } disable(c) { if (EN[c] !== undefined) this._I[EN[c]] = 0; } isEnabled(c) { return EN[c] !== undefined && !!this._I[EN[c]]; }
    viewport(x, y, w, h) { const I = this._I; I[0] = x; I[1] = y; I[2] = w; I[3] = h; } scissor(x, y, w, h) { const I = this._I; I[4] = x; I[5] = y; I[6] = w; I[7] = h; }
    depthMask(b) { this._I[10] = b ? 1 : 0; } depthFunc(f) { this._I[11] = f; } depthRange(a, b) { this._F[9] = a; this._F[10] = b; }
    blendFunc(s, d) { this.blendFuncSeparate(s, d, s, d); } blendFuncSeparate(a, b, c, d) { const I = this._I; I[13] = a; I[14] = b; I[15] = c; I[16] = d; } blendEquation(e) { this._I[17] = this._I[18] = e; } blendEquationSeparate(a, b) { this._I[17] = a; this._I[18] = b; } blendColor(r, g, b, a) { this._F.set([r, g, b, a], 0); }
    colorMask(r, g, b, a) { this._I[19] = (r ? 1 : 0) | (g ? 2 : 0) | (b ? 4 : 0) | (a ? 8 : 0); } cullFace(m) { this._I[21] = m; } frontFace(m) { this._I[22] = m; } polygonOffset(f, u) { this._F[11] = f; this._F[12] = u; } lineWidth(w) { this._F[13] = w; }
    stencilFunc(f, r, m) { this.stencilFuncSeparate(1032, f, r, m); } stencilFuncSeparate(w, f, r, m) { const I = this._I; for (const b of this._sides(w)) { I[b] = f; I[b + 1] = r; I[b + 2] = m; } } stencilMask(m) { this.stencilMaskSeparate(1032, m); } stencilMaskSeparate(w, m) { for (const b of this._sides(w)) this._I[b + 6] = m; }
    stencilOp(a, b, c) { this.stencilOpSeparate(1032, a, b, c); } stencilOpSeparate(w, x, y, z) { const I = this._I; for (const b of this._sides(w)) { I[b + 3] = x; I[b + 4] = y; I[b + 5] = z; } } _sides(w) { return w === 1028 ? [24] : w === 1029 ? [31] : [24, 31]; }
    clearColor(r, g, b, a) { this._F.set([r, g, b, a], 4); } clearDepth(d) { this._F[8] = d; } clearStencil(s) { this._I[40] = s; } clear(m) { this._target(); D.clear(this._I, this._F, m); this._dirty = true; }
    // buffers and attributes
    createBuffer() { return new WebGLBuffer(D.buf()); } isBuffer(b) { return b instanceof WebGLBuffer && !!b.h; } deleteBuffer(b) { if (b && b.h) { D.buffree(b.h); b.h = 0; } }
    bindBuffer(t, b) { if (t === 34963) this._vao.eb = b; else if (t === 34962) this._ab = b; else (this._ub || (this._ub = {}))[t] = b; } _buf(t) { const b = t === 34963 ? this._vao.eb : t === 34962 ? this._ab : this._ub && this._ub[t]; if (!b) this._err = 1282; return b; }
    bufferData(t, d, u) { const b = this._buf(t); if (b) { D.bufdata(b.h, d); b.n = typeof d === "number" ? d : d ? d.byteLength : 0; b.u = u; } } bufferSubData(t, o, d, so, n) { const b = this._buf(t); if (b) D.bufsub(b.h, o, so || n ? d.subarray(so || 0, n ? (so || 0) + n : undefined) : d); } getBufferParameter(t, p) { const b = this._buf(t); return b ? p === 34660 ? b.n : b.u : null; }
    enableVertexAttribArray(i) { this._vao.a[i * 8] = 1; } disableVertexAttribArray(i) { this._vao.a[i * 8] = 0; }
    vertexAttribPointer(i, n, t, z, s, o) { const a = this._vao.a, k = i * 8; if (!this._ab) { this._err = 1282; return; } a[k + 1] = this._ab.h; a[k + 2] = n; a[k + 3] = t; a[k + 4] = z ? 1 : 0; a[k + 5] = s; a[k + 6] = o; } vertexAttribIPointer(i, n, t, s, o) { this.vertexAttribPointer(i, n, t, false, s, o); } vertexAttribDivisor(i, d) { this._vao.a[i * 8 + 7] = d; } _sync() {}
    vertexAttrib1f(i, x) { this._F.set([x, 0, 0, 1], 16 + i * 4); } vertexAttrib2f(i, x, y) { this._F.set([x, y, 0, 1], 16 + i * 4); } vertexAttrib3f(i, x, y, z) { this._F.set([x, y, z, 1], 16 + i * 4); } vertexAttrib4f(i, x, y, z, w) { this._F.set([x, y, z, w], 16 + i * 4); }
    vertexAttrib1fv(i, v) { this.vertexAttrib1f(i, v[0]); } vertexAttrib2fv(i, v) { this.vertexAttrib2f(i, v[0], v[1]); } vertexAttrib3fv(i, v) { this.vertexAttrib3f(i, v[0], v[1], v[2]); } vertexAttrib4fv(i, v) { this.vertexAttrib4f(i, v[0], v[1], v[2], v[3]); }
    getVertexAttrib(i, p) { const a = this._vao.a, k = i * 8; return p === 34338 ? !!a[k] : p === 34339 ? a[k + 2] : p === 34340 ? a[k + 5] : p === 34341 ? a[k + 3] : p === 34922 ? !!a[k + 4] : p === 34342 ? this._F.slice(16 + i * 4, 20 + i * 4) : null; }
    createVertexArray() { const a = new Int32Array(128); for (let i = 0; i < 16; i++) { a[i * 8 + 2] = 4; a[i * 8 + 3] = 5126; } return { eb: null, a }; } deleteVertexArray() {} isVertexArray(v) { return !!v; } bindVertexArray(v) { this._vao = v || this._vao0; }
    // shaders and programs
    createShader(t) { const s = new WebGLShader(0); s.t = t; s.src = ""; s.log = ""; return s; } isShader(s) { return s instanceof WebGLShader; } isProgram(p) { return p instanceof WebGLProgram; } shaderSource(s, t) { s.src = String(t); } getShaderSource(s) { return s.src; } deleteShader(s) { if (s) s.gone = true; }
    compileShader(s) { if (s.h) D.shfree(s.h); s.h = 0; const r = D.shader(s.t === 35632, s.src); if (typeof r === "number") { s.h = r; s.log = ""; } else { s.log = r; warn("shader: " + r); } }
    getShaderParameter(s, p) { return p === 35713 ? !!s.h : p === 35663 ? s.t : p === 35712 ? !!s.gone : null; } getShaderInfoLog(s) { return s.log; }
    createProgram() { const p = new WebGLProgram(0); p.s = []; p.b = {}; p.log = ""; p.u = []; p.a = []; return p; } attachShader(p, s) { p.s.push(s); } detachShader(p, s) { p.s = p.s.filter(x => x !== s); } getAttachedShaders(p) { return p.s.slice(); } bindAttribLocation(p, i, n) { p.b[n] = i; }
    linkProgram(p) {
      if (p.h) D.pfree(p.h); p.h = 0; p.u = []; p.a = []; const v = p.s.find(s => s.t === 35633), f = p.s.find(s => s.t === 35632), b = []; for (const k in p.b) b.push(k, p.b[k]);
      const r = v && f ? D.link(v.h, f.h, b) : "ERROR: a shader is missing"; if (typeof r !== "number") { p.log = r; warn("program: " + r); return; } p.h = r; p.log = "";
      const i = D.info(r), take = (l, o) => { for (let k = 0; k < l.length; k += 6) o.push({ name: l[k] + (l[k + 4] ? "[0]" : ""), type: TYPE[l[k + 1] + "," + l[k + 2] + "," + l[k + 3]] || 0, size: l[k + 4] || 1, _l: l[k + 5], _c: l[k + 2] * l[k + 3] }); }; take(i[0], p.u); take(i[1], p.a);
    }
    getProgramParameter(p, q) { return q === 35714 ? !!p.h : q === 35715 ? true : q === 35718 ? p.u.length : q === 35721 ? p.a.length : q === 35717 ? p.s.length : q === 35712 ? !!p.gone : null; } getProgramInfoLog(p) { return p.log; } deleteProgram(p) { if (p && p.h) { D.pfree(p.h); p.h = 0; p.gone = true; } } useProgram(p) { this._prog = p; this._I[41] = p ? p.h : 0; }
    getActiveUniform(p, i) { return p.u[i] || null; } getActiveAttrib(p, i) { return p.a[i] || null; } getAttribLocation(p, n) { const a = p.a.find(x => x.name === n); return a ? a._l : -1; }
    getUniformLocation(p, n) { n = String(n); let e = 0; const m = /^(.*)\[(\d+)\]$/.exec(n); let u = p.u.find(x => x.name === n || x.name === n + "[0]"); if (!u && m) { u = p.u.find(x => x.name === m[1] + "[0]"); e = +m[2]; if (u && e >= u.size) u = null; } if (!u) return null; const l = new WebGLUniformLocation(); l.p = p; l.i = u._l; l.e = e; l.c = u._c; return l; }
    getUniform() { return null; } _u(l, v, ints) { if (l && l.p === this._prog && l.p.h) D.uni(l.p.h, l.i, l.e, v, ints, v.length); }
    uniform1f(l, x) { f1[0] = x; this._u(l, f1, 0); } uniform2f(l, x, y) { f2[0] = x; f2[1] = y; this._u(l, f2, 0); } uniform3f(l, x, y, z) { f3[0] = x; f3[1] = y; f3[2] = z; this._u(l, f3, 0); } uniform4f(l, x, y, z, w) { f4[0] = x; f4[1] = y; f4[2] = z; f4[3] = w; this._u(l, f4, 0); }
    uniform1i(l, x) { i1[0] = x; this._u(l, i1, 1); } uniform2i(l, x, y) { this._u(l, new Int32Array([x, y]), 1); } uniform3i(l, x, y, z) { this._u(l, new Int32Array([x, y, z]), 1); } uniform4i(l, x, y, z, w) { this._u(l, new Int32Array([x, y, z, w]), 1); } uniform1ui(l, x) { this.uniform1i(l, x); }
    // textures and the pictures drawn into
    createTexture() { return new WebGLTexture(D.tex()); } isTexture(t) { return t instanceof WebGLTexture && !!t.h; } deleteTexture(t) { if (t && t.h) { D.texfree(t.h); for (let i = 0; i < 96; i++) if (this._bound[i] === t) { this._bound[i] = null; this._I[TEX + i] = 0; } t.h = 0; } }
    activeTexture(u) { this._unit = (u - 33984) & 31; } bindTexture(t, x) { const k = set(t) * 32 + this._unit; this._bound[k] = x || null; this._I[TEX + k] = x ? x.h : 0; } _tex(t) { const x = this._bound[set(t) * 32 + this._unit]; if (!x) this._err = 1282; return x; }
    pixelStorei(p, v) { this._up[p] = +v; } texParameteri(t, p, v) { const x = this._tex(t); if (x) { D.texpar(x.h, p, v); (x.p || (x.p = {}))[p] = v; } } texParameterf(t, p, v) { this.texParameteri(t, p, v); } getTexParameter(t, p) { const x = this._tex(t); return x && x.p && x.p[p] || null; } generateMipmap(t) { const x = this._tex(t); if (x) D.mip(x.h); }
    texImage2D(t, l, inner, w, h, b, fmt, type, d) {
      const x = this._tex(t), up = this._up; if (!x) return;
      if (arguments.length < 9) { const s = pixels(b); fmt = w; type = h; if (!s) { D.teximg(x.h, faceOf(t), l, inner, 1, 1, 1, 6408, 5121, new Uint8Array([0, 0, 0, 0]), 4, 0, 0); return; } D.teximg(x.h, faceOf(t), l, inner, s.width, s.height, 1, 6408, 5121, s.data, 1, !!up[37440], !!up[37441]); return; }
      if (d && typeof d === "object" && D.teximg(x.h, faceOf(t), l, inner, w, h, 1, fmt, type, d, up[3317], !!up[37440], !!up[37441]) === false) this._err = 1282; if (!d) D.teximg(x.h, faceOf(t), l, inner, w, h, 1, fmt, type, null, up[3317], 0, 0);
    }
    texSubImage2D(t, l, x, y, w, h, fmt, type, d) {
      const q = this._tex(t), up = this._up; if (!q) return;
      if (arguments.length < 9) { const s = pixels(fmt); if (s) D.texsub(q.h, faceOf(t), l, 0, s.width, s.height, 1, 6408, 5121, s.data, 1, !!up[37440], !!up[37441], x, y, 0); return; }
      D.texsub(q.h, faceOf(t), l, 0, w, h, 1, fmt, type, d, up[3317], !!up[37440], !!up[37441], x, y, 0);
    }
    compressedTexImage2D() { this._err = 1280; } compressedTexSubImage2D() { this._err = 1280; }
    copyTexImage2D(t, l, f, x, y, w, h) { const q = this._tex(t); if (q) { D.teximg(q.h, faceOf(t), l, f, w, h, 1, f, 5121, null, 4, 0, 0); this._target(); D.copytex(this._I, this._F, q.h, faceOf(t), l, 0, 0, x, y, w, h); } } copyTexSubImage2D(t, l, xo, yo, x, y, w, h) { const q = this._tex(t); if (q) { this._target(); D.copytex(this._I, this._F, q.h, faceOf(t), l, xo, yo, x, y, w, h); } }
    createFramebuffer() { const f = new WebGLFramebuffer(0); f.c = [0, 0, 0, 0]; f.f = [0, 0, 0, 0]; f.z = 0; f.zf = 0; return f; } isFramebuffer(f) { return f instanceof WebGLFramebuffer; } deleteFramebuffer(f) { if (this._fb === f) this._fb = null; } bindFramebuffer(t, f) { this._fb = f || null; }
    framebufferTexture2D(t, a, tt, x, l) { const f = this._fb; if (f) this._attach(f, a, x ? x.h : 0, faceOf(tt) | l << 8); } framebufferRenderbuffer(t, a, rt, r) { const f = this._fb; if (f) this._attach(f, a, r ? r.h : 0, 0); } _attach(f, a, h, k) { if (a >= 36064 && a < 36068) { f.c[a - 36064] = h; f.f[a - 36064] = k; } else { f.z = h; f.zf = k; } }
    checkFramebufferStatus() { return 36053; } getFramebufferAttachmentParameter() { return null; } createRenderbuffer() { return new WebGLRenderbuffer(D.tex()); } isRenderbuffer(r) { return r instanceof WebGLRenderbuffer; } deleteRenderbuffer(r) { if (r && r.h) { D.texfree(r.h); r.h = 0; } } bindRenderbuffer(t, r) { this._rb = r || null; }
    renderbufferStorage(t, f, w, h) { if (this._rb) D.teximg(this._rb.h, 0, 0, f, w, h, 1, 6408, 5121, null, 4, 0, 0); } renderbufferStorageMultisample(t, n, f, w, h) { this.renderbufferStorage(t, f, w, h); } getRenderbufferParameter() { return null; }
    readPixels(x, y, w, h, f, t, d) { this._target(); if (d) D.read(this._I, this._F, x, y, w, h, t === 5126, d); }
    _target() { const I = this._I, f = this._fb; I[52] = f ? 1 : 0; if (f) { for (let i = 0; i < 4; i++) { I[42 + i] = f.c[i]; I[46 + i] = f.f[i]; } I[50] = f.z; I[51] = f.zf; } }
    _draw(m, first, n, type, inst) { this._target(); const v = this._vao; if (v !== this._vao0) { this._keep = this._vao0.a.slice(); this._I.set(v.a, ATT); } D.draw(this._I, this._F, m, first, n, type, type ? v.eb ? v.eb.h : 0 : 0, inst); this._dirty = true; if (v !== this._vao0) this._I.set(this._keep, ATT); }
    drawArrays(m, f, n) { this._draw(m, f, n, 0, 1); } drawElements(m, n, t, o) { this._draw(m, o, n, t, 1); } drawArraysInstanced(m, f, n, i) { this._draw(m, f, n, 0, i); } drawElementsInstanced(m, n, t, o, i) { this._draw(m, o, n, t, i); }
  }
  const f1 = new Float32Array(1), f2 = new Float32Array(2), f3 = new Float32Array(3), f4 = new Float32Array(4), i1 = new Int32Array(1), P = WebGLRenderingContext.prototype;
  for (let n = 1; n <= 4; n++) { P["uniform" + n + "fv"] = function (l, v) { this._u(l, v instanceof Float32Array ? v : new Float32Array(v), 0); }; P["uniform" + n + "iv"] = P["uniform" + n + "uiv"] = function (l, v) { this._u(l, v instanceof Int32Array ? v : new Int32Array(v), 1); }; if (n > 1) P["uniformMatrix" + n + "fv"] = function (l, t, v) { v = v instanceof Float32Array ? v : new Float32Array(v); if (t) { const o = new Float32Array(v.length); for (let k = 0; k < v.length; k += n * n) for (let r = 0; r < n; r++) for (let c = 0; c < n; c++) o[k + c * n + r] = v[k + r * n + c]; v = o; } this._u(l, v, 0); }; }
  for (const k in K) { Object.defineProperty(P, k, { value: K[k], enumerable: true }); Object.defineProperty(WebGLRenderingContext, k, { value: K[k], enumerable: true }); }
  function pixels(s) {                 // an ImageData, a canvas or an image as { width, height, data }, top row first; null when there is no picture yet
    if (!s) return null; if (s.data && s.width) return s; if (s._pixels) return s._pixels(); return null;
  }
  return { WebGLRenderingContext, WebGLBuffer, WebGLTexture, WebGLProgram, WebGLShader, WebGLFramebuffer, WebGLRenderbuffer, WebGLUniformLocation };
})
