#pragma once
// The playground's canvas language: a small subset of JavaScript that drives
// a Canvas the way a page's script drives a CanvasRenderingContext2D, by the
// same names, so code written for a browser canvas runs as written:
//
//   const g = ctx.createLinearGradient(0, 0, width, 0);
//   g.addColorStop(0, "#f43f5e"); g.addColorStop(1, "#6366f1");
//   ctx.fillStyle = g;
//   for (let i = 0; i < 12; i++) {
//     ctx.beginPath();
//     ctx.arc(60 + i * 45, 120 + Math.sin(t * 2 + i) * 40, 18, 0, Math.PI * 2);
//     ctx.fill();
//   }
//
// The language: numbers, strings (with `template ${literals}`), booleans,
// arrays, object literals, let/const/var, functions and arrow functions
// (closures included), if/else, for, for...of, while, break/continue/return,
// the usual operators, Math, console.log, String(), Number(), toFixed().
// No classes, prototypes, exceptions or async; every declaration is scoped
// to its function, like var. `ctx.` is optional: a bare fillRect(...) or
// fillStyle = ... reaches the context.
//
// The whole script runs once per frame from a clean state, with `t` the time
// in seconds (also `time`), `width`/`height` the canvas size and
// `mouseX`/`mouseY` the pointer in canvas coordinates. Math.random() starts
// from the same seed every frame, so a random picture holds still.
//
// Errors carry a line number. Nothing here throws: the browser build does not
// catch exceptions, so failure is a flag every step checks. A frame that runs
// past its step budget (an endless loop) stops with an error instead of
// hanging the page.
#include "../canvas.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace playground {

struct ScriptError {
    int line = 0;          ///< 1-based; 0 when there is no error
    std::string message;
    bool ok() const { return message.empty(); }
};

// ---------------------------------------------------------------------------
// Names the interpreter knows. Interned first, in this order, so a name's
// symbol id IS its enum value and dispatch is a switch. The context's
// properties come last and in a block: their index is `id - N_fillStyle`.
// ---------------------------------------------------------------------------
#define PG_NAMES(X)                                                                                    \
    X(ctx) X(canvas) X(Math) X(console) X(log) X(getContext)                                           \
    X(PI) X(E) X(t) X(time) X(width) X(height) X(mouseX) X(mouseY) X(frame)                            \
    X(sin) X(cos) X(tan) X(asin) X(acos) X(atan) X(atan2) X(sqrt) X(abs) X(min) X(max) X(floor)       \
    X(ceil) X(round) X(trunc) X(sign) X(pow) X(exp) X(log2) X(log10) X(hypot) X(random)               \
    X(String) X(Number) X(length) X(push) X(pop) X(forEach) X(map) X(toFixed) X(addColorStop)         \
    X(Path2D)                                                                                          \
    X(save) X(restore) X(reset) X(scale) X(rotate) X(translate) X(transform) X(setTransform)           \
    X(resetTransform) X(fillRect) X(strokeRect) X(clearRect) X(beginPath) X(closePath) X(moveTo)      \
    X(lineTo) X(quadraticCurveTo) X(bezierCurveTo) X(arc) X(arcTo) X(ellipse) X(rect) X(roundRect)    \
    X(fill) X(stroke) X(clip) X(isPointInPath) X(isPointInStroke) X(fillText) X(strokeText)           \
    X(measureText) X(createLinearGradient) X(createRadialGradient) X(createConicGradient)              \
    X(setLineDash) X(getLineDash) X(beginLayer) X(endLayer) X(fillCircle) X(strokeCircle) X(addPath)  \
    X(drawImage) X(createPattern) X(getImageData) X(putImageData)                                     \
    X(fillStyle) X(strokeStyle) X(lineWidth) X(lineCap) X(lineJoin) X(miterLimit) X(lineDashOffset)   \
    X(globalAlpha) X(globalCompositeOperation) X(filter) X(shadowColor) X(shadowBlur)                 \
    X(shadowOffsetX) X(shadowOffsetY) X(font) X(textAlign) X(textBaseline) X(direction)               \
    X(letterSpacing) X(wordSpacing) X(fontKerning) X(imageSmoothingEnabled) X(imageSmoothingQuality)

enum Name : int {
#define PG_ENUM(n) N_##n,
    PG_NAMES(PG_ENUM)
#undef PG_ENUM
    N_Count
};
inline const char* const* nameStrings() {
    static const char* const names[] = {
#define PG_STR(n) #n,
        PG_NAMES(PG_STR)
#undef PG_STR
    };
    return names;
}
constexpr int kPropCount = N_Count - N_fillStyle;
inline bool isContextMethod(int id) { return id >= N_save && id <= N_putImageData; }
inline bool isContextProp(int id) { return id >= N_fillStyle && id < N_Count; }

// ---------------------------------------------------------------------------
// Values.
// ---------------------------------------------------------------------------
struct Env;
struct Value {
    enum Type : std::uint8_t { Undefined, Null, Number, Boolean, String, Array, Object, Gradient, Path,
                               Function, Context, CanvasEl, MathNS, ConsoleNS };
    Type type = Undefined;
    double n = 0;
    std::string s;
    std::shared_ptr<void> ref;   // vector<Value>, map<string, Value>, CanvasGradient, Path2D or Closure

    static Value num(double v) { Value r; r.type = Number; r.n = v; return r; }
    static Value boolean(bool v) { Value r; r.type = Boolean; r.n = v ? 1 : 0; return r; }
    static Value str(std::string v) { Value r; r.type = String; r.s = std::move(v); return r; }
    static Value of(Type t) { Value r; r.type = t; return r; }
    std::vector<Value>& arr() const { return *static_cast<std::vector<Value>*>(ref.get()); }
    std::map<std::string, Value>& obj() const { return *static_cast<std::map<std::string, Value>*>(ref.get()); }
    CanvasGradient& grad() const { return *static_cast<CanvasGradient*>(ref.get()); }
    Path2D& path() const { return *static_cast<Path2D*>(ref.get()); }
};
inline Value makeArray(std::vector<Value> items = {}) {
    Value v = Value::of(Value::Array); v.ref = std::make_shared<std::vector<Value>>(std::move(items)); return v;
}
inline Value makeObject() {
    Value v = Value::of(Value::Object); v.ref = std::make_shared<std::map<std::string, Value>>(); return v;
}

struct Env {
    std::vector<std::pair<int, Value>> vars;
    std::shared_ptr<Env> parent;
    Value* find(int sym) {
        for (Env* e = this; e; e = e->parent.get())
            for (auto& v : e->vars) if (v.first == sym) return &v.second;
        return nullptr;
    }
    void declare(int sym, Value v) {
        for (auto& x : vars) if (x.first == sym) { x.second = std::move(v); return; }
        vars.emplace_back(sym, std::move(v));
    }
};
struct Closure { int node; std::shared_ptr<Env> env; };

inline std::string numberText(double v) {
    if (std::isnan(v)) return "NaN";
    if (std::isinf(v)) return v > 0 ? "Infinity" : "-Infinity";
    if (v == std::floor(v) && std::fabs(v) < 1e21) { char b[32]; std::snprintf(b, sizeof b, "%.0f", v); return std::string(b) == "-0" ? "0" : b; }
    // The shortest text that reads back as the same double, as JS prints.
    char b[40];
    for (int p = 1; p <= 17; ++p) { std::snprintf(b, sizeof b, "%.*g", p, v); if (std::strtod(b, nullptr) == v) break; }
    return b;
}
inline std::string toText(const Value& v) {
    switch (v.type) {
        case Value::Undefined: return "undefined";
        case Value::Null: return "null";
        case Value::Number: return numberText(v.n);
        case Value::Boolean: return v.n != 0 ? "true" : "false";
        case Value::String: return v.s;
        case Value::Array: {
            std::string out;
            const auto& a = v.arr();
            for (std::size_t i = 0; i < a.size(); ++i) { if (i) out += ','; if (a[i].type != Value::Undefined && a[i].type != Value::Null) out += toText(a[i]); }
            return out;
        }
        case Value::Object: return "[object Object]";
        case Value::Gradient: return "[object CanvasGradient]";
        case Value::Path: return "[object Path2D]";
        case Value::Function: return "function";
        case Value::Context: return "[object CanvasRenderingContext2D]";
        case Value::CanvasEl: return "[object HTMLCanvasElement]";
        case Value::MathNS: return "[object Math]";
        case Value::ConsoleNS: return "[object console]";
    }
    return "";
}
inline double toNumber(const Value& v) {
    switch (v.type) {
        case Value::Number: case Value::Boolean: return v.n;
        case Value::Null: return 0;
        case Value::String: {
            const char* b = v.s.c_str();
            while (*b == ' ' || *b == '\t' || *b == '\n') ++b;
            if (!*b) return 0;
            char* end = nullptr;
            const double d = std::strtod(b, &end);
            while (end && (*end == ' ' || *end == '\t' || *end == '\n')) ++end;
            return end && !*end ? d : NAN;
        }
        default: return NAN;
    }
}
inline bool truthy(const Value& v) {
    switch (v.type) {
        case Value::Undefined: case Value::Null: return false;
        case Value::Number: return v.n != 0 && !std::isnan(v.n);
        case Value::Boolean: return v.n != 0;
        case Value::String: return !v.s.empty();
        default: return true;
    }
}
inline const char* typeName(const Value& v) {
    static const char* names[] = {"undefined", "null", "a number", "a boolean", "a string", "an array", "an object",
                                  "a gradient", "a Path2D", "a function", "the context", "the canvas", "Math", "console"};
    return names[v.type];
}

// ---------------------------------------------------------------------------
// Lexer.
// ---------------------------------------------------------------------------
struct Token {
    enum Kind : std::uint8_t { End, Number, String, Template, Ident, Punct } kind = End;
    std::string text;
    double num = 0;
    int line = 1;
    std::vector<std::string> parts;   // Template: text, expression source, text, ...
};

inline bool lex(const std::string& src, int firstLine, std::vector<Token>& out, ScriptError& err) {
    static const char* const kPuncts[] = {"===", "!==", "**=", "**", "==", "!=", "<=", ">=", "&&", "||", "++", "--",
                                          "+=", "-=", "*=", "/=", "%=", "=>"};
    int line = firstLine;
    std::size_t i = 0;
    const std::size_t n = src.size();
    const auto fail = [&](const std::string& m) { err.line = line; err.message = m; return false; };
    while (i < n) {
        const char c = src[i];
        if (c == '\n') { ++line; ++i; continue; }
        if (c == ' ' || c == '\t' || c == '\r') { ++i; continue; }
        if (c == '/' && i + 1 < n && src[i + 1] == '/') { while (i < n && src[i] != '\n') ++i; continue; }
        if (c == '/' && i + 1 < n && src[i + 1] == '*') {
            i += 2;
            while (i + 1 < n && !(src[i] == '*' && src[i + 1] == '/')) { if (src[i] == '\n') ++line; ++i; }
            if (i + 1 >= n) return fail("unterminated comment");
            i += 2;
            continue;
        }
        Token tok;
        tok.line = line;
        if (std::isdigit(static_cast<unsigned char>(c)) || (c == '.' && i + 1 < n && std::isdigit(static_cast<unsigned char>(src[i + 1])))) {
            const char* start = src.c_str() + i;
            char* end = nullptr;
            tok.num = (c == '0' && i + 1 < n && (src[i + 1] == 'x' || src[i + 1] == 'X'))
                          ? static_cast<double>(std::strtoll(start, &end, 16)) : std::strtod(start, &end);
            i += static_cast<std::size_t>(end - start);
            if (i < n && (std::isalpha(static_cast<unsigned char>(src[i])) || src[i] == '_')) return fail("bad number");
            tok.kind = Token::Number;
            out.push_back(std::move(tok));
            continue;
        }
        if (std::isalpha(static_cast<unsigned char>(c)) || c == '_' || c == '$') {
            const std::size_t s = i;
            while (i < n && (std::isalnum(static_cast<unsigned char>(src[i])) || src[i] == '_' || src[i] == '$')) ++i;
            tok.kind = Token::Ident;
            tok.text = src.substr(s, i - s);
            out.push_back(std::move(tok));
            continue;
        }
        if (c == '"' || c == '\'') {
            ++i;
            std::string s;
            while (i < n && src[i] != c) {
                if (src[i] == '\n') return fail("unterminated string");
                if (src[i] == '\\' && i + 1 < n) {
                    const char e = src[++i];
                    s += e == 'n' ? '\n' : e == 't' ? '\t' : e == 'r' ? '\r' : e == '0' ? '\0' : e;
                    ++i;
                    continue;
                }
                s += src[i++];
            }
            if (i >= n) return fail("unterminated string");
            ++i;
            tok.kind = Token::String;
            tok.text = std::move(s);
            out.push_back(std::move(tok));
            continue;
        }
        if (c == '`') {
            ++i;
            std::string text;
            while (true) {
                if (i >= n) return fail("unterminated template string");
                if (src[i] == '`') { ++i; break; }
                if (src[i] == '\\' && i + 1 < n) { const char e = src[++i]; text += e == 'n' ? '\n' : e == 't' ? '\t' : e; ++i; continue; }
                if (src[i] == '$' && i + 1 < n && src[i + 1] == '{') {
                    i += 2;
                    const std::size_t s = i;
                    int depth = 1;
                    while (i < n && depth > 0) {
                        if (src[i] == '{') ++depth;
                        else if (src[i] == '}') --depth;
                        if (depth > 0) ++i;
                    }
                    if (i >= n) return fail("unterminated ${ in template string");
                    tok.parts.push_back(std::move(text));
                    text.clear();
                    tok.parts.push_back(src.substr(s, i - s));
                    ++i;
                    continue;
                }
                if (src[i] == '\n') ++line;
                text += src[i++];
            }
            tok.parts.push_back(std::move(text));
            tok.kind = Token::Template;
            out.push_back(std::move(tok));
            continue;
        }
        bool matched = false;
        for (const char* p : kPuncts) {
            const std::size_t len = std::strlen(p);
            if (src.compare(i, len, p) == 0) { tok.kind = Token::Punct; tok.text = p; i += len; matched = true; break; }
        }
        if (!matched) {
            if (!std::strchr("+-*/%=<>!()[]{},;.?:", c)) return fail(std::string("unexpected character '") + c + "'");
            tok.kind = Token::Punct;
            tok.text = std::string(1, c);
            ++i;
        }
        out.push_back(std::move(tok));
    }
    Token end;
    end.line = line;
    out.push_back(end);
    return true;
}

// ---------------------------------------------------------------------------
// Syntax tree: nodes in one pool, children by index.
// ---------------------------------------------------------------------------
enum NodeKind : std::uint8_t {
    K_Num, K_Str, K_Tmpl, K_Var, K_Arr, K_Obj, K_Func, K_Unary, K_Binary, K_And, K_Or, K_Cond, K_Assign,
    K_Update, K_Member, K_Index, K_Call, K_New, K_Seq, K_Bool, K_Null, K_Undef,
    K_Expr, K_Decl, K_Block, K_If, K_For, K_ForOf, K_While, K_Return, K_Break, K_Continue, K_FuncDecl, K_Empty
};
enum BinOp : int { B_Add, B_Sub, B_Mul, B_Div, B_Mod, B_Pow, B_Lt, B_Gt, B_Le, B_Ge, B_Eq, B_Ne, B_SEq, B_SNe };

struct Node {
    NodeKind kind = K_Empty;
    int line = 0;
    int op = 0;
    int sym = -1;
    double num = 0;
    bool flag = false;                // Update: prefix; Func: expression body
    std::string str;
    std::vector<int> kids;            // -1 for an absent optional child
    std::vector<int> params;          // Func params; Decl names
};

struct Program {
    std::vector<Node> nodes;
    std::vector<int> body;
    std::vector<std::string> symbols;
    std::unordered_map<std::string, int> symbolIds;
    Program() {
        for (int i = 0; i < N_Count; ++i) intern(nameStrings()[i]);
    }
    int intern(const std::string& s) {
        auto it = symbolIds.find(s);
        if (it != symbolIds.end()) return it->second;
        const int id = static_cast<int>(symbols.size());
        symbols.push_back(s);
        symbolIds.emplace(s, id);
        return id;
    }
};

class Parser {
public:
    Parser(Program& program, std::vector<Token> tokens, ScriptError& err) : p_(program), toks_(std::move(tokens)), err_(err) {}

    bool program() {
        while (!failed() && peek().kind != Token::End) {
            const int s = statement();
            if (s >= 0) p_.body.push_back(s);
        }
        return !failed();
    }
    int expressionOnly() {   // a template literal's ${...}
        const int e = expression();
        if (!failed() && peek().kind != Token::End) fail("unexpected '" + peek().text + "' in ${...}");
        return e;
    }

private:
    Program& p_;
    std::vector<Token> toks_;
    std::size_t at_ = 0;
    ScriptError& err_;

    bool failed() const { return !err_.ok(); }
    const Token& peek(std::size_t ahead = 0) const { return toks_[std::min(at_ + ahead, toks_.size() - 1)]; }
    const Token& next() { const Token& t = toks_[at_]; if (at_ + 1 < toks_.size()) ++at_; return t; }
    bool is(const char* punct, std::size_t ahead = 0) const { const Token& t = peek(ahead); return t.kind == Token::Punct && t.text == punct; }
    bool isWord(const char* word, std::size_t ahead = 0) const { const Token& t = peek(ahead); return t.kind == Token::Ident && t.text == word; }
    bool accept(const char* punct) { if (is(punct)) { next(); return true; } return false; }
    int fail(const std::string& m, int line = -1) {
        if (err_.ok()) {
            err_.line = line >= 0 ? line : peek().line;
            err_.message = m;
        }
        return -1;
    }
    bool expect(const char* punct) {
        if (accept(punct)) return true;
        const Token& t = peek();
        fail(std::string("expected '") + punct + "' but found " + (t.kind == Token::End ? std::string("the end") : "'" + describe(t) + "'"));
        return false;
    }
    static std::string describe(const Token& t) {
        if (t.kind == Token::Number) return numberText(t.num);
        if (t.kind == Token::String) return "\"" + t.text + "\"";
        if (t.kind == Token::Template) return "`...`";
        return t.text;
    }
    int add(NodeKind kind, int line) {
        Node n; n.kind = kind; n.line = line;
        p_.nodes.push_back(std::move(n));
        return static_cast<int>(p_.nodes.size()) - 1;
    }
    // A reference into the pool: never hold one across a call that parses,
    // which can grow the pool and move it.
    Node& node(int i) { return p_.nodes[static_cast<std::size_t>(i)]; }
    int identifier(const char* what) {
        if (peek().kind != Token::Ident) { fail(std::string("expected ") + what); return -1; }
        return p_.intern(next().text);
    }

    // ----- statements -----
    int statement() {
        const Token& t = peek();
        const int line = t.line;
        if (accept(";")) return add(K_Empty, line);
        if (is("{")) return block();
        if (t.kind == Token::Ident) {
            if (t.text == "let" || t.text == "const" || t.text == "var") { const int d = declaration(); accept(";"); return d; }
            if (t.text == "if") {
                next();
                if (!expect("(")) return -1;
                const int c = expression();
                if (!expect(")")) return -1;
                const int a = statement();
                int b = -1;
                if (isWord("else")) { next(); b = statement(); }
                const int n = add(K_If, line);
                node(n).kids = {c, a, b};
                return n;
            }
            if (t.text == "while") {
                next();
                if (!expect("(")) return -1;
                const int c = expression();
                if (!expect(")")) return -1;
                const int body = statement();
                const int n = add(K_While, line);
                node(n).kids = {c, body};
                return n;
            }
            if (t.text == "for") return forStatement();
            if (t.text == "function") {
                next();
                const int name = identifier("a function name");
                if (name < 0) return -1;
                const int f = functionRest(line, false);
                if (f < 0) return -1;
                node(f).kind = K_FuncDecl;
                node(f).sym = name;
                return f;
            }
            if (t.text == "return") {
                next();
                int v = -1;
                if (!is(";") && !is("}") && peek().kind != Token::End && peek().line == line) v = expression();
                accept(";");
                const int n = add(K_Return, line);
                node(n).kids = {v};
                return n;
            }
            if (t.text == "break" || t.text == "continue") {
                next();
                accept(";");
                return add(t.text == "break" ? K_Break : K_Continue, line);
            }
        }
        const int e = expression();
        if (failed()) return -1;
        // An expression statement ends at ';', a '}' or a new line.
        if (!accept(";") && !is("}") && peek().kind != Token::End && peek().line == toks_[at_ - 1].line)
            return fail("unexpected '" + describe(peek()) + "'");
        const int n = add(K_Expr, line);
        node(n).kids = {e};
        return n;
    }
    int block() {
        const int line = peek().line;
        if (!expect("{")) return -1;
        const int n = add(K_Block, line);
        while (!failed() && !is("}")) {
            if (peek().kind == Token::End) return fail("missing '}'", line);
            const int s = statement();
            node(n).kids.push_back(s);
        }
        next();
        return n;
    }
    int declaration() {
        const int line = next().line;   // let / const / var
        const int n = add(K_Decl, line);
        do {
            const int name = identifier("a variable name");
            if (name < 0) return -1;
            int init = -1;
            if (accept("=")) init = assignment();
            node(n).params.push_back(name);
            node(n).kids.push_back(init);
        } while (!failed() && accept(","));
        return n;
    }
    int forStatement() {
        const int line = next().line;
        if (!expect("(")) return -1;
        // for (const x of list)
        if ((isWord("let") || isWord("const") || isWord("var")) && peek(1).kind == Token::Ident && isWord("of", 2)) {
            next();
            const int name = p_.intern(next().text);
            next();
            const int list = expression();
            if (!expect(")")) return -1;
            const int body = statement();
            const int n = add(K_ForOf, line);
            node(n).sym = name;
            node(n).kids = {list, body};
            return n;
        }
        int init = -1, cond = -1, step = -1;
        if (!is(";")) init = (isWord("let") || isWord("const") || isWord("var")) ? declaration() : expression();
        if (!expect(";")) return -1;
        if (!is(";")) cond = expression();
        if (!expect(";")) return -1;
        if (!is(")")) step = expression();
        if (!expect(")")) return -1;
        const int body = statement();
        const int n = add(K_For, line);
        node(n).kids = {init, cond, step, body};
        return n;
    }
    // After "function name" or at "(" of an arrow: parameters, then the body.
    int functionRest(int line, bool arrow) {
        const int f = add(K_Func, line);
        if (!arrow || is("(")) {
            if (!expect("(")) return -1;
            while (!failed() && !is(")")) {
                const int param = identifier("a parameter name");
                if (param < 0) return -1;
                node(f).params.push_back(param);
                if (!accept(",")) break;
            }
            if (!expect(")")) return -1;
        } else {
            const int param = identifier("a parameter name");
            if (param < 0) return -1;
            node(f).params.push_back(param);
        }
        if (arrow) {
            if (!expect("=>")) return -1;
            if (!is("{")) {
                const int e = assignment();
                node(f).flag = true;
                node(f).kids = {e};
                return f;
            }
        }
        const int body = block();
        node(f).kids = {body};
        return f;
    }

    // ----- expressions -----
    int expression() {
        const int line = peek().line;
        const int first = assignment();
        if (!is(",")) return first;
        const int n = add(K_Seq, line);
        node(n).kids.push_back(first);
        while (!failed() && accept(",")) { const int k = assignment(); node(n).kids.push_back(k); }
        return n;
    }
    bool arrowAhead() const {
        if (peek().kind == Token::Ident && is("=>", 1)) return true;
        if (!is("(")) return false;
        int depth = 0;
        for (std::size_t k = at_; k < toks_.size(); ++k) {
            const Token& t = toks_[k];
            if (t.kind == Token::End) return false;
            if (t.kind != Token::Punct) continue;
            if (t.text == "(") ++depth;
            else if (t.text == ")" && --depth == 0) return k + 1 < toks_.size() && toks_[k + 1].kind == Token::Punct && toks_[k + 1].text == "=>";
        }
        return false;
    }
    int assignment() {
        const int line = peek().line;
        if (arrowAhead()) return functionRest(line, true);
        const int target = conditional();
        if (failed()) return -1;
        static const char* const ops[] = {"=", "+=", "-=", "*=", "/=", "%=", "**="};
        for (int k = 0; k < 7; ++k) {
            if (!is(ops[k])) continue;
            const NodeKind tk = node(target).kind;
            if (tk != K_Var && tk != K_Member && tk != K_Index) return fail("cannot assign to this");
            next();
            const int value = assignment();
            const int n = add(K_Assign, line);
            node(n).op = k;   // 0 '=', then the B_ op of + - * / % ** by position
            node(n).kids = {target, value};
            return n;
        }
        return target;
    }
    int conditional() {
        const int line = peek().line;
        const int c = logicalOr();
        if (!is("?")) return c;
        next();
        const int a = assignment();
        if (!expect(":")) return -1;
        const int b = assignment();
        const int n = add(K_Cond, line);
        node(n).kids = {c, a, b};
        return n;
    }
    int logicalOr() {
        int left = logicalAnd();
        while (!failed() && is("||")) {
            const int line = next().line;
            const int n = add(K_Or, line);
            const int right = logicalAnd();
            node(n).kids = {left, right};
            left = n;
        }
        return left;
    }
    int logicalAnd() {
        int left = binary(0);
        while (!failed() && is("&&")) {
            const int line = next().line;
            const int n = add(K_And, line);
            const int right = binary(0);
            node(n).kids = {left, right};
            left = n;
        }
        return left;
    }
    // Precedence climbing over equality, relational, additive, multiplicative.
    int binary(int level) {
        static const std::vector<std::vector<std::pair<const char*, BinOp>>> levels = {
            {{"===", B_SEq}, {"!==", B_SNe}, {"==", B_Eq}, {"!=", B_Ne}},
            {{"<=", B_Le}, {">=", B_Ge}, {"<", B_Lt}, {">", B_Gt}},
            {{"+", B_Add}, {"-", B_Sub}},
            {{"*", B_Mul}, {"/", B_Div}, {"%", B_Mod}},
        };
        if (level >= static_cast<int>(levels.size())) return exponent();
        int left = binary(level + 1);
        for (;;) {
            if (failed()) return -1;
            bool found = false;
            for (const auto& op : levels[static_cast<std::size_t>(level)]) {
                if (!is(op.first)) continue;
                const int line = next().line;
                const int right = binary(level + 1);
                const int n = add(K_Binary, line);
                node(n).op = op.second;
                node(n).kids = {left, right};
                left = n;
                found = true;
                break;
            }
            if (!found) return left;
        }
    }
    int exponent() {
        const int base = unary();
        if (!is("**")) return base;
        const int line = next().line;
        const int power = exponent();
        const int n = add(K_Binary, line);
        node(n).op = B_Pow;
        node(n).kids = {base, power};
        return n;
    }
    int unary() {
        const int line = peek().line;
        if (is("-") || is("+") || is("!")) {
            const char op = next().text[0];
            const int e = unary();
            const int n = add(K_Unary, line);
            node(n).op = op;
            node(n).kids = {e};
            return n;
        }
        if (is("++") || is("--")) {
            const char op = next().text[0];
            const int e = unary();
            const int n = add(K_Update, line);
            node(n).op = op;
            node(n).flag = true;
            node(n).kids = {e};
            return n;
        }
        if (isWord("typeof")) return fail("typeof is not supported");
        return postfix();
    }
    int postfix() {
        int e = callOrMember();
        if (!failed() && (is("++") || is("--")) && peek().line == toks_[at_ - 1].line) {
            const int line = peek().line;
            const char op = next().text[0];
            const int n = add(K_Update, line);
            node(n).op = op;
            node(n).kids = {e};
            e = n;
        }
        return e;
    }
    int callOrMember() {
        int e = primary();
        for (;;) {
            if (failed()) return -1;
            const int line = peek().line;
            if (accept(".")) {
                if (peek().kind != Token::Ident) return fail("expected a name after '.'");
                const int n = add(K_Member, line);
                node(n).sym = p_.intern(next().text);
                node(n).kids = {e};
                e = n;
            } else if (accept("[")) {
                const int index = expression();
                if (!expect("]")) return -1;
                const int n = add(K_Index, line);
                node(n).kids = {e, index};
                e = n;
            } else if (accept("(")) {
                const int n = add(K_Call, line);
                node(n).kids.push_back(e);
                arguments(n);
                e = n;
            } else {
                return e;
            }
        }
    }
    void arguments(int n) {
        while (!failed() && !is(")")) {
            const int a = assignment();
            node(n).kids.push_back(a);
            if (!accept(",")) break;
        }
        expect(")");
    }
    int primary() {
        const Token& t = peek();
        const int line = t.line;
        switch (t.kind) {
            case Token::Number: { const int n = add(K_Num, line); node(n).num = next().num; return n; }
            case Token::String: { const int n = add(K_Str, line); node(n).str = next().text; return n; }
            case Token::Template: {
                const Token tok = next();
                const int n = add(K_Tmpl, line);
                for (std::size_t k = 0; k < tok.parts.size(); ++k) {
                    if (k % 2 == 0) {
                        const int s = add(K_Str, line);
                        node(s).str = tok.parts[k];
                        node(n).kids.push_back(s);
                        continue;
                    }
                    std::vector<Token> inner;
                    if (!lex(tok.parts[k], line, inner, err_)) return -1;
                    Parser sub(p_, std::move(inner), err_);
                    const int e = sub.expressionOnly();
                    if (failed()) return -1;
                    node(n).kids.push_back(e);
                }
                return n;
            }
            case Token::Ident: {
                const std::string word = t.text;
                if (word == "true" || word == "false") { next(); const int n = add(K_Bool, line); node(n).num = word == "true"; return n; }
                if (word == "null") { next(); return add(K_Null, line); }
                if (word == "undefined") { next(); return add(K_Undef, line); }
                if (word == "function") { next(); if (peek().kind == Token::Ident) next(); return functionRest(line, false); }
                if (word == "new") {
                    next();
                    const int cls = identifier("a class name after new");
                    if (cls < 0) return -1;
                    const int n = add(K_New, line);
                    node(n).sym = cls;
                    if (accept("(")) arguments(n);
                    return n;
                }
                static const char* const reserved[] = {"let", "const", "var", "if", "else", "for", "while", "return", "break", "continue", "class", "this"};
                for (const char* r : reserved)
                    if (word == r) return fail("unexpected '" + word + "'");
                next();
                const int n = add(K_Var, line);
                node(n).sym = p_.intern(word);
                return n;
            }
            case Token::Punct: {
                if (accept("(")) {
                    const int e = expression();
                    if (!expect(")")) return -1;
                    return e;
                }
                if (accept("[")) {
                    const int n = add(K_Arr, line);
                    while (!failed() && !is("]")) {
                        const int k = assignment();
                        node(n).kids.push_back(k);
                        if (!accept(",")) break;
                    }
                    if (!expect("]")) return -1;
                    return n;
                }
                if (accept("{")) {
                    const int n = add(K_Obj, line);
                    while (!failed() && !is("}")) {
                        const Token& k = peek();
                        if (k.kind != Token::Ident && k.kind != Token::String) return fail("expected a property name");
                        const std::string key = next().text;
                        const int keyNode = add(K_Str, line);
                        node(keyNode).str = key;
                        int value;
                        if (accept(":")) value = assignment();
                        else { value = add(K_Var, line); node(value).sym = p_.intern(key); }   // { x } shorthand
                        node(n).kids.push_back(keyNode);
                        node(n).kids.push_back(value);
                        if (!accept(",")) break;
                    }
                    if (!expect("}")) return -1;
                    return n;
                }
                return fail("unexpected '" + t.text + "'");
            }
            case Token::End: return fail("unexpected end of script");
        }
        return fail("unexpected token");
    }
};

// ---------------------------------------------------------------------------
// The interpreter.
// ---------------------------------------------------------------------------
class Script {
public:
    struct Inputs {
        float t = 0, width = 640, height = 480, mouseX = 0, mouseY = 0;
        int frame = 0;
        Color background{255, 255, 255};   // what clearRect() reveals
    };

    // Parses `source`; on failure the error says where. A failed compile
    // keeps nothing, so run() then draws nothing.
    ScriptError compile(const std::string& source) {
        program_ = Program();
        ScriptError err;
        std::vector<Token> tokens;
        if (lex(source, 1, tokens, err)) {
            Parser parser(program_, std::move(tokens), err);
            parser.program();
        }
        compiled_ = err.ok();
        if (!compiled_) program_ = Program();
        return err;
    }

    // One frame: runs the whole script against `canvas`, whose current
    // transform and clip are the script's canvas space. Every state change
    // the script makes is undone afterwards, even after an error.
    ScriptError run(Canvas& canvas, const Inputs& in) {
        error_ = ScriptError{};
        logs_.clear();
        if (!compiled_) return error_;
        c_ = &canvas;
        in_ = in;
        steps_ = 0;
        depth_ = 0;
        rng_ = 0x9e3779b9u;
        saveDepth_ = layerDepth_ = 0;
        canvas.save();
        base_ = canvas.getTransform();
        resetState();
        globals_ = std::make_shared<Env>();
        env_ = globals_;
        hoist(program_.body, *globals_);
        for (int s : program_.body) {
            exec(s);
            if (failed()) break;
            if (flow_ != Flow::Normal) { flow_ = Flow::Normal; if (returning_) break; }
        }
        unwind();
        canvas.restore();
        globals_.reset();
        env_.reset();
        c_ = nullptr;
        return error_;
    }

    const std::vector<std::string>& logs() const { return logs_; }

private:
    enum class Flow { Normal, Break, Continue, Return };
    static constexpr long kMaxSteps = 4000000;
    static constexpr int kMaxDepth = 200;
    static constexpr std::size_t kMaxLogs = 40;

    Program program_;
    bool compiled_ = false;
    ScriptError error_;
    std::vector<std::string> logs_;
    Canvas* c_ = nullptr;
    Inputs in_;
    std::array<float, 6> base_{1, 0, 0, 1, 0, 0};
    std::shared_ptr<Env> globals_, env_;
    Flow flow_ = Flow::Normal;
    bool returning_ = false;
    Value returned_;
    long steps_ = 0;
    int depth_ = 0;
    std::uint32_t rng_ = 1;
    int saveDepth_ = 0, layerDepth_ = 0;
    // What the context's properties read back as, with a copy per save().
    struct State { std::array<Value, kPropCount> props; Color shadowColor{0, 0, 0, 0}; std::vector<float> dash; };
    std::vector<State> states_;

    bool failed() const { return !error_.ok(); }
    Value fail(int line, const std::string& m) {
        if (error_.ok()) { error_.line = line; error_.message = m; }
        return Value{};
    }
    const Node& node(int i) const { return program_.nodes[static_cast<std::size_t>(i)]; }
    const std::string& symbol(int s) const { return program_.symbols[static_cast<std::size_t>(s)]; }
    bool tick(int line) {
        if (++steps_ <= kMaxSteps) return true;
        fail(line, "stopped: the script ran too long for one frame (an endless loop?)");
        return false;
    }

    // ----- context state -----
    State& state() { return states_.back(); }
    Value& prop(int id) { return state().props[static_cast<std::size_t>(id - N_fillStyle)]; }
    void resetState() {
        states_.assign(1, State{});
        const auto s = [](const char* v) { return Value::str(v); };
        auto& p = state().props;
        const auto set = [&](int id, Value v) { p[static_cast<std::size_t>(id - N_fillStyle)] = std::move(v); };
        set(N_fillStyle, s("#000000")); set(N_strokeStyle, s("#000000")); set(N_lineWidth, Value::num(1));
        set(N_lineCap, s("butt")); set(N_lineJoin, s("miter")); set(N_miterLimit, Value::num(10));
        set(N_lineDashOffset, Value::num(0)); set(N_globalAlpha, Value::num(1));
        set(N_globalCompositeOperation, s("source-over")); set(N_filter, s("none"));
        set(N_shadowColor, s("rgba(0, 0, 0, 0)")); set(N_shadowBlur, Value::num(0));
        set(N_shadowOffsetX, Value::num(0)); set(N_shadowOffsetY, Value::num(0));
        set(N_font, s("10px sans-serif")); set(N_textAlign, s("start")); set(N_textBaseline, s("alphabetic"));
        set(N_direction, s("inherit")); set(N_letterSpacing, s("0px")); set(N_wordSpacing, s("0px"));
        set(N_fontKerning, s("auto")); set(N_imageSmoothingEnabled, Value::boolean(true));
        set(N_imageSmoothingQuality, s("low"));
        // The canvas carries whatever the frame drew before; the script
        // starts from a fresh context's state.
        Canvas& c = *c_;
        c.setFillStyle(Color{0, 0, 0}); c.setStrokeStyle(Color{0, 0, 0});
        c.setLineWidth(1); c.setLineCap("butt"); c.setLineJoin("miter"); c.setMiterLimit(10);
        c.setLineDash({}); c.setLineDashOffset(0); c.setGlobalAlpha(1); c.setGlobalCompositeOperation("source-over");
        c.setFilter("none"); c.setShadow(Color{0, 0, 0, 0}, 0, 0, 0); c.setFont("10px sans-serif");
        c.setTextAlign("start"); c.setTextBaseline("alphabetic"); c.setDirection("inherit");
        c.setLetterSpacing("0px"); c.setWordSpacing("0px"); c.setFontKerning("auto");
        c.setImageSmoothingEnabled(true); c.setImageSmoothingQuality("low");
        c.beginPath();
    }
    void unwind() {
        while (layerDepth_ > 0) { c_->endLayer(); --layerDepth_; }
        while (saveDepth_ > 0) { c_->restore(); --saveDepth_; }
        states_.resize(1);
    }
    void applyShadow() {
        c_->setShadow(state().shadowColor, static_cast<float>(prop(N_shadowBlur).n),
                      static_cast<float>(prop(N_shadowOffsetX).n), static_cast<float>(prop(N_shadowOffsetY).n));
    }
    // Assignment to a context property: what the browser accepts, it sets
    // and reads back; what it would ignore, this ignores too.
    void setProp(int id, const Value& v, int line) {
        Canvas& c = *c_;
        const auto number = [&](bool positive) -> bool {
            if (v.type != Value::Number && v.type != Value::String && v.type != Value::Boolean) return false;
            const double d = toNumber(v);
            return std::isfinite(d) && (!positive || d > 0);
        };
        switch (id) {
            case N_fillStyle: case N_strokeStyle: {
                const bool isFill = id == N_fillStyle;
                if (v.type == Value::Gradient) {
                    if (isFill) c.setFillStyle(v.grad()); else c.setStrokeStyle(v.grad());
                } else if (v.type == Value::String) {
                    Color col;
                    if (!parseCssColor(v.s, col)) return;
                    if (isFill) c.setFillStyle(col); else c.setStrokeStyle(col);
                } else {
                    fail(line, symbol(id) + " takes a colour string or a gradient, not " + typeName(v));
                    return;
                }
                prop(id) = v;
                return;
            }
            case N_lineWidth: if (!number(true)) return; c.setLineWidth(static_cast<float>(toNumber(v))); break;
            case N_miterLimit: if (!number(true)) return; c.setMiterLimit(static_cast<float>(toNumber(v))); break;
            case N_lineDashOffset: if (!number(false)) return; c.setLineDashOffset(static_cast<float>(toNumber(v))); break;
            case N_globalAlpha: {
                if (!number(false)) return;
                const double a = toNumber(v);
                if (a < 0 || a > 1) return;
                c.setGlobalAlpha(static_cast<float>(a));
                break;
            }
            case N_shadowBlur: case N_shadowOffsetX: case N_shadowOffsetY: {
                if (!number(false) || (id == N_shadowBlur && toNumber(v) < 0)) return;
                prop(id) = Value::num(toNumber(v));
                applyShadow();
                return;
            }
            case N_shadowColor: {
                Color col;
                if (v.type != Value::String || !parseCssColor(v.s, col)) return;
                state().shadowColor = col;
                prop(id) = v;
                applyShadow();
                return;
            }
            case N_imageSmoothingEnabled: c.setImageSmoothingEnabled(truthy(v)); prop(id) = Value::boolean(truthy(v)); return;
            default: {
                const std::string s = toText(v);
                switch (id) {
                    case N_lineCap: if (s != "butt" && s != "round" && s != "square") return; c.setLineCap(s); break;
                    case N_lineJoin: if (s != "miter" && s != "round" && s != "bevel") return; c.setLineJoin(s); break;
                    case N_globalCompositeOperation: c.setGlobalCompositeOperation(s); break;
                    case N_filter: c.setFilter(s); break;
                    case N_font: c.setFont(s); break;
                    case N_textAlign: c.setTextAlign(s); break;
                    case N_textBaseline: c.setTextBaseline(s); break;
                    case N_direction: c.setDirection(s); break;
                    case N_letterSpacing: c.setLetterSpacing(s); break;
                    case N_wordSpacing: c.setWordSpacing(s); break;
                    case N_fontKerning: c.setFontKerning(s); break;
                    case N_imageSmoothingQuality: c.setImageSmoothingQuality(s); break;
                    default: return;
                }
                prop(id) = Value::str(s);
                return;
            }
        }
        prop(id) = Value::num(toNumber(v));
    }

    // ----- statements -----
    void hoist(const std::vector<int>& stmts, Env& env) {
        for (int s : stmts) {
            if (s < 0 || node(s).kind != K_FuncDecl) continue;
            env.declare(node(s).sym, closure(s));
        }
    }
    Value closure(int fn) {
        Value v = Value::of(Value::Function);
        v.ref = std::make_shared<Closure>(Closure{fn, env_});
        return v;
    }
    void exec(int s) {
        if (s < 0 || failed()) return;
        const Node& n = node(s);
        if (!tick(n.line)) return;
        switch (n.kind) {
            case K_Empty: case K_FuncDecl: return;   // functions were hoisted
            case K_Expr: eval(n.kids[0]); return;
            case K_Decl:
                for (std::size_t k = 0; k < n.params.size(); ++k) {
                    Value v = n.kids[k] >= 0 ? eval(n.kids[k]) : Value{};
                    if (failed()) return;
                    env_->declare(n.params[k], std::move(v));
                }
                return;
            case K_Block:
                hoist(n.kids, *env_);
                for (int k : n.kids) { exec(k); if (failed() || flow_ != Flow::Normal) return; }
                return;
            case K_If: {
                const bool c = truthy(eval(n.kids[0]));
                if (failed()) return;
                exec(c ? n.kids[1] : n.kids[2]);
                return;
            }
            case K_While:
                for (;;) {
                    const bool c = truthy(eval(n.kids[0]));
                    if (failed() || !c) return;
                    exec(n.kids[1]);
                    if (!loopFlow()) return;
                    if (!tick(n.line)) return;
                }
            case K_For: {
                if (n.kids[0] >= 0) { if (node(n.kids[0]).kind == K_Decl) exec(n.kids[0]); else eval(n.kids[0]); }
                for (;;) {
                    if (failed()) return;
                    if (n.kids[1] >= 0 && !truthy(eval(n.kids[1]))) return;
                    if (failed()) return;
                    exec(n.kids[3]);
                    if (!loopFlow()) return;
                    if (n.kids[2] >= 0) eval(n.kids[2]);
                    if (!tick(n.line)) return;
                }
            }
            case K_ForOf: {
                const Value list = eval(n.kids[0]);
                if (failed()) return;
                std::vector<Value> items;
                if (list.type == Value::Array) items = list.arr();
                else if (list.type == Value::String) for (char ch : list.s) items.push_back(Value::str(std::string(1, ch)));
                else { fail(n.line, std::string("for...of needs an array, not ") + typeName(list)); return; }
                for (Value& item : items) {
                    env_->declare(n.sym, std::move(item));
                    exec(n.kids[1]);
                    if (!loopFlow()) return;
                }
                return;
            }
            case K_Return:
                returned_ = n.kids[0] >= 0 ? eval(n.kids[0]) : Value{};
                flow_ = Flow::Return;
                returning_ = true;
                return;
            case K_Break: flow_ = Flow::Break; return;
            case K_Continue: flow_ = Flow::Continue; return;
            default: eval(s); return;
        }
    }
    // After a loop body: false to leave the loop.
    bool loopFlow() {
        if (failed()) return false;
        if (flow_ == Flow::Break) { flow_ = Flow::Normal; return false; }
        if (flow_ == Flow::Continue) flow_ = Flow::Normal;
        return flow_ == Flow::Normal;
    }

    // ----- expressions -----
    Value lookup(int sym, int line) {
        if (Value* v = env_->find(sym)) return *v;
        switch (sym) {
            case N_ctx: return Value::of(Value::Context);
            case N_canvas: return Value::of(Value::CanvasEl);
            case N_Math: return Value::of(Value::MathNS);
            case N_console: return Value::of(Value::ConsoleNS);
            case N_PI: return Value::num(3.141592653589793);
            case N_E: return Value::num(2.718281828459045);
            case N_t: case N_time: return Value::num(in_.t);
            case N_width: return Value::num(in_.width);
            case N_height: return Value::num(in_.height);
            case N_mouseX: return Value::num(in_.mouseX);
            case N_mouseY: return Value::num(in_.mouseY);
            case N_frame: return Value::num(in_.frame);
            default: break;
        }
        if (isContextProp(sym)) return prop(sym);
        return fail(line, symbol(sym) + " is not defined");
    }
    void assignVar(int sym, Value v, int line) {
        if (Value* slot = env_->find(sym)) { *slot = std::move(v); return; }
        if (isContextProp(sym)) { setProp(sym, v, line); return; }
        // An undeclared name becomes a global, as in sloppy-mode JS.
        globals_->declare(sym, std::move(v));
    }
    Value binary(int op, const Value& a, const Value& b) {
        switch (op) {
            case B_Add:
                if (a.type == Value::String || b.type == Value::String || a.type == Value::Array || b.type == Value::Array)
                    return Value::str(toText(a) + toText(b));
                return Value::num(toNumber(a) + toNumber(b));
            case B_Sub: return Value::num(toNumber(a) - toNumber(b));
            case B_Mul: return Value::num(toNumber(a) * toNumber(b));
            case B_Div: return Value::num(toNumber(a) / toNumber(b));
            case B_Mod: return Value::num(std::fmod(toNumber(a), toNumber(b)));
            case B_Pow: return Value::num(std::pow(toNumber(a), toNumber(b)));
            case B_Lt: case B_Gt: case B_Le: case B_Ge: {
                if (a.type == Value::String && b.type == Value::String) {
                    const int c = a.s.compare(b.s);
                    return Value::boolean(op == B_Lt ? c < 0 : op == B_Gt ? c > 0 : op == B_Le ? c <= 0 : c >= 0);
                }
                const double x = toNumber(a), y = toNumber(b);
                return Value::boolean(op == B_Lt ? x < y : op == B_Gt ? x > y : op == B_Le ? x <= y : x >= y);
            }
            case B_Eq: case B_Ne: case B_SEq: case B_SNe: {
                const bool strict = op == B_SEq || op == B_SNe;
                bool eq;
                const bool nullish = (a.type == Value::Undefined || a.type == Value::Null) && (b.type == Value::Undefined || b.type == Value::Null);
                if (a.type == b.type) {
                    if (a.type == Value::Number || a.type == Value::Boolean) eq = a.n == b.n;
                    else if (a.type == Value::String) eq = a.s == b.s;
                    else if (a.type == Value::Undefined || a.type == Value::Null) eq = true;
                    else eq = a.ref == b.ref && (a.ref || a.type == b.type);
                } else if (strict) eq = false;
                else if (nullish) eq = true;
                else if (a.type == Value::Undefined || a.type == Value::Null || b.type == Value::Undefined || b.type == Value::Null) eq = false;
                else eq = toNumber(a) == toNumber(b);
                return Value::boolean((op == B_Eq || op == B_SEq) ? eq : !eq);
            }
            default: return Value{};
        }
    }

    Value eval(int e) {
        if (e < 0 || failed()) return Value{};
        const Node& n = node(e);
        if (!tick(n.line)) return Value{};
        switch (n.kind) {
            case K_Num: return Value::num(n.num);
            case K_Str: return Value::str(n.str);
            case K_Bool: return Value::boolean(n.num != 0);
            case K_Null: return Value::of(Value::Null);
            case K_Undef: return Value{};
            case K_Tmpl: {
                std::string out;
                for (int k : n.kids) { out += toText(eval(k)); if (failed()) return Value{}; }
                return Value::str(std::move(out));
            }
            case K_Var: return lookup(n.sym, n.line);
            case K_Arr: {
                std::vector<Value> items;
                items.reserve(n.kids.size());
                for (int k : n.kids) { items.push_back(eval(k)); if (failed()) return Value{}; }
                return makeArray(std::move(items));
            }
            case K_Obj: {
                Value o = makeObject();
                for (std::size_t k = 0; k + 1 < n.kids.size(); k += 2) {
                    Value v = eval(n.kids[k + 1]);
                    if (failed()) return Value{};
                    o.obj()[node(n.kids[k]).str] = std::move(v);
                }
                return o;
            }
            case K_Func: return closure(e);
            case K_Seq: { Value v; for (int k : n.kids) v = eval(k); return v; }
            case K_Unary: {
                const Value v = eval(n.kids[0]);
                if (n.op == '!') return Value::boolean(!truthy(v));
                return Value::num(n.op == '-' ? -toNumber(v) : toNumber(v));
            }
            case K_Binary: {
                const Value a = eval(n.kids[0]);
                const Value b = eval(n.kids[1]);
                if (failed()) return Value{};
                return binary(n.op, a, b);
            }
            case K_And: { Value a = eval(n.kids[0]); return truthy(a) ? eval(n.kids[1]) : a; }
            case K_Or: { Value a = eval(n.kids[0]); return truthy(a) ? a : eval(n.kids[1]); }
            case K_Cond: return truthy(eval(n.kids[0])) ? eval(n.kids[1]) : eval(n.kids[2]);
            case K_Assign: {
                Value v = eval(n.kids[1]);
                if (failed()) return Value{};
                if (n.op != 0) {
                    static const int ops[] = {0, B_Add, B_Sub, B_Mul, B_Div, B_Mod, B_Pow};
                    const Value old = eval(n.kids[0]);
                    if (failed()) return Value{};
                    v = binary(ops[n.op], old, v);
                }
                store(n.kids[0], v, n.line);
                return v;
            }
            case K_Update: {
                const Value old = eval(n.kids[0]);
                if (failed()) return Value{};
                const double before = toNumber(old);
                const Value after = Value::num(n.op == '+' ? before + 1 : before - 1);
                store(n.kids[0], after, n.line);
                return n.flag ? after : Value::num(before);
            }
            case K_Member: {
                const Value obj = eval(n.kids[0]);
                if (failed()) return Value{};
                return member(obj, n.sym, n.line);
            }
            case K_Index: {
                const Value obj = eval(n.kids[0]);
                const Value index = eval(n.kids[1]);
                if (failed()) return Value{};
                if (obj.type == Value::Array) {
                    const double i = toNumber(index);
                    const auto& a = obj.arr();
                    if (i >= 0 && i < static_cast<double>(a.size()) && i == std::floor(i)) return a[static_cast<std::size_t>(i)];
                    return Value{};
                }
                if (obj.type == Value::String) {
                    const double i = toNumber(index);
                    if (i >= 0 && i < static_cast<double>(obj.s.size())) return Value::str(std::string(1, obj.s[static_cast<std::size_t>(i)]));
                    return Value{};
                }
                if (obj.type == Value::Object) {
                    auto& m = obj.obj();
                    auto it = m.find(toText(index));
                    return it == m.end() ? Value{} : it->second;
                }
                return fail(n.line, std::string("cannot index ") + typeName(obj));
            }
            case K_Call: return call(n);
            case K_New: {
                if (n.sym != N_Path2D) return fail(n.line, "only new Path2D() is available here");
                Value p = Value::of(Value::Path);
                if (n.kids.empty()) { p.ref = std::make_shared<Path2D>(); return p; }
                const Value a = eval(n.kids[0]);
                if (failed()) return Value{};
                if (a.type == Value::Path) p.ref = std::make_shared<Path2D>(a.path());
                else p.ref = std::make_shared<Path2D>(Path2D(toText(a)));
                return p;
            }
            default: return fail(n.line, "not an expression");
        }
    }
    void store(int target, const Value& v, int line) {
        const Node& t = node(target);
        if (t.kind == K_Var) { assignVar(t.sym, v, line); return; }
        const Value obj = eval(t.kids[0]);
        if (failed()) return;
        if (t.kind == K_Member) {
            if (obj.type == Value::Context) {
                if (!isContextProp(t.sym)) { fail(line, "ctx." + symbol(t.sym) + " cannot be set"); return; }
                setProp(t.sym, v, line);
                return;
            }
            if (obj.type == Value::Object) { obj.obj()[symbol(t.sym)] = v; return; }
            if (obj.type == Value::Array && t.sym == N_length) {
                const double len = toNumber(v);
                if (len >= 0 && len <= 1e7 && len == std::floor(len)) obj.arr().resize(static_cast<std::size_t>(len));
                return;
            }
            fail(line, "cannot set ." + symbol(t.sym) + " on " + typeName(obj));
            return;
        }
        const Value index = eval(t.kids[1]);
        if (failed()) return;
        if (obj.type == Value::Array) {
            const double i = toNumber(index);
            if (!(i >= 0 && i < 1e7 && i == std::floor(i))) { fail(line, "bad array index " + toText(index)); return; }
            auto& a = obj.arr();
            if (static_cast<std::size_t>(i) >= a.size()) a.resize(static_cast<std::size_t>(i) + 1);
            a[static_cast<std::size_t>(i)] = v;
            return;
        }
        if (obj.type == Value::Object) { obj.obj()[toText(index)] = v; return; }
        fail(line, std::string("cannot index ") + typeName(obj));
    }
    Value member(const Value& obj, int sym, int line) {
        switch (obj.type) {
            case Value::Context:
                if (isContextProp(sym)) return prop(sym);
                if (sym == N_canvas) return Value::of(Value::CanvasEl);
                break;
            case Value::CanvasEl:
                if (sym == N_width) return Value::num(in_.width);
                if (sym == N_height) return Value::num(in_.height);
                break;
            case Value::MathNS:
                if (sym == N_PI) return Value::num(3.141592653589793);
                if (sym == N_E) return Value::num(2.718281828459045);
                break;
            case Value::Array: if (sym == N_length) return Value::num(static_cast<double>(obj.arr().size())); break;
            case Value::String: if (sym == N_length) return Value::num(static_cast<double>(obj.s.size())); break;
            case Value::Object: {
                auto& m = obj.obj();
                auto it = m.find(symbol(sym));
                return it == m.end() ? Value{} : it->second;
            }
            case Value::Undefined: case Value::Null:
                return fail(line, "cannot read ." + symbol(sym) + " of " + toText(obj));
            default: break;
        }
        return Value{};
    }

    // ----- calls -----
    Value call(const Node& n) {
        const int calleeNode = n.kids[0];
        const Node& callee = node(calleeNode);
        std::vector<Value> args;
        const auto evalArgs = [&]() -> bool {
            args.reserve(n.kids.size() - 1);
            for (std::size_t k = 1; k < n.kids.size(); ++k) { args.push_back(eval(n.kids[k])); if (failed()) return false; }
            return true;
        };
        if (callee.kind == K_Member) {
            const Value obj = eval(callee.kids[0]);
            if (failed()) return Value{};
            const int name = callee.sym;
            // A function kept in an object property is called like one.
            if (obj.type == Value::Object) {
                Value f = member(obj, name, n.line);
                if (!evalArgs()) return Value{};
                return invoke(f, args, n.line, symbol(name));
            }
            if (!evalArgs()) return Value{};
            return method(obj, name, args, n.line);
        }
        if (callee.kind == K_Var) {
            // Copied before the arguments run: they may declare variables,
            // which can move the one found here.
            const Value* found = env_->find(callee.sym);
            const bool own = found != nullptr;
            const Value fn = own ? *found : Value{};
            if (!evalArgs()) return Value{};
            if (own) return invoke(fn, args, n.line, symbol(callee.sym));
            // Bare names: Math's functions, then the context's methods.
            const Value m = mathFunction(callee.sym, args, n.line);
            if (m.type != Value::Undefined || failed()) return m;
            if (callee.sym == N_String) return Value::str(args.empty() ? "" : toText(args[0]));
            if (callee.sym == N_Number) return Value::num(args.empty() ? 0 : toNumber(args[0]));
            if (isContextMethod(callee.sym)) return contextMethod(callee.sym, args, n.line);
            return fail(n.line, symbol(callee.sym) + " is not defined");
        }
        const Value f = eval(calleeNode);
        if (!evalArgs()) return Value{};
        return invoke(f, args, n.line, "this expression");
    }
    Value invoke(const Value& f, const std::vector<Value>& args, int line, const std::string& what) {
        if (f.type != Value::Function) return fail(line, what + " is not a function");
        if (depth_ >= kMaxDepth) return fail(line, "too much recursion");
        const Closure& cl = *static_cast<Closure*>(f.ref.get());
        const Node& fn = node(cl.node);
        auto env = std::make_shared<Env>();
        env->parent = cl.env;
        for (std::size_t k = 0; k < fn.params.size(); ++k) env->vars.emplace_back(fn.params[k], k < args.size() ? args[k] : Value{});
        std::shared_ptr<Env> saved = env_;
        env_ = env;
        ++depth_;
        Value result;
        if (fn.flag) result = eval(fn.kids[0]);
        else {
            exec(fn.kids[0]);
            if (flow_ == Flow::Return) result = std::move(returned_);
            flow_ = Flow::Normal;
        }
        returning_ = false;
        returned_ = Value{};
        --depth_;
        env_ = saved;
        return result;
    }
    Value method(const Value& obj, int name, std::vector<Value>& args, int line) {
        switch (obj.type) {
            case Value::Context: return contextMethod(name, args, line);
            case Value::CanvasEl:
                if (name == N_getContext) return Value::of(Value::Context);
                break;
            case Value::MathNS: {
                const Value m = mathFunction(name, args, line);
                if (m.type != Value::Undefined || failed()) return m;
                break;
            }
            case Value::ConsoleNS:
                if (name == N_log) {
                    std::string line_;
                    for (std::size_t k = 0; k < args.size(); ++k) { if (k) line_ += ' '; line_ += toText(args[k]); }
                    if (logs_.size() < kMaxLogs) logs_.push_back(std::move(line_));
                    return Value{};
                }
                break;
            case Value::Gradient:
                if (name == N_addColorStop) {
                    if (args.size() < 2) return fail(line, "addColorStop(offset, colour) needs 2 arguments");
                    const double offset = toNumber(args[0]);
                    if (!(offset >= 0 && offset <= 1)) return fail(line, "addColorStop: the offset " + toText(args[0]) + " is outside 0..1");
                    if (!obj.grad().addColorStop(static_cast<float>(offset), toText(args[1])))
                        return fail(line, "addColorStop: \"" + toText(args[1]) + "\" is not a colour");
                    return Value{};
                }
                break;
            case Value::Path: return pathMethod(obj.path(), name, args, line);
            case Value::Array: {
                auto& a = obj.arr();
                if (name == N_push) { for (Value& v : args) a.push_back(std::move(v)); return Value::num(static_cast<double>(a.size())); }
                if (name == N_pop) { if (a.empty()) return Value{}; Value v = a.back(); a.pop_back(); return v; }
                if (name == N_forEach || name == N_map) {
                    if (args.empty()) return fail(line, symbol(name) + " needs a function");
                    const Value f = args[0];
                    const std::vector<Value> items = a;   // the callback may change the array
                    std::vector<Value> out;
                    for (std::size_t k = 0; k < items.size(); ++k) {
                        Value r = invoke(f, {items[k], Value::num(static_cast<double>(k))}, line, symbol(name) + "'s argument");
                        if (failed()) return Value{};
                        if (name == N_map) out.push_back(std::move(r));
                    }
                    return name == N_map ? makeArray(std::move(out)) : Value{};
                }
                break;
            }
            case Value::Number:
                if (name == N_toFixed) {
                    const int digits = args.empty() ? 0 : std::clamp(static_cast<int>(toNumber(args[0])), 0, 20);
                    // JS picks the larger of two equally near answers, so a
                    // half rounds away from zero; printf would round it to even.
                    const double k = std::pow(10.0, digits);
                    double x = obj.n;
                    if (std::isfinite(x) && std::fabs(x * k) < 1e15) x = std::round(x * k) / k;
                    char b[64];
                    std::snprintf(b, sizeof b, "%.*f", digits, x);
                    return Value::str(b);
                }
                break;
            case Value::Undefined: case Value::Null:
                return fail(line, "cannot call ." + symbol(name) + "() on " + toText(obj));
            default: break;
        }
        return fail(line, std::string(typeName(obj)) + " has no method " + symbol(name) + "()");
    }

    double random01() {
        // xorshift32: the same sequence every frame.
        rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5;
        return (rng_ >> 8) / 16777216.0;
    }
    // Undefined when `name` is not one of Math's functions.
    Value mathFunction(int name, const std::vector<Value>& args, int line) {
        const auto a = [&](std::size_t k) { return k < args.size() ? toNumber(args[k]) : NAN; };
        switch (name) {
            case N_sin: return Value::num(std::sin(a(0)));
            case N_cos: return Value::num(std::cos(a(0)));
            case N_tan: return Value::num(std::tan(a(0)));
            case N_asin: return Value::num(std::asin(a(0)));
            case N_acos: return Value::num(std::acos(a(0)));
            case N_atan: return Value::num(std::atan(a(0)));
            case N_atan2: return Value::num(std::atan2(a(0), a(1)));
            case N_sqrt: return Value::num(std::sqrt(a(0)));
            case N_abs: return Value::num(std::fabs(a(0)));
            case N_floor: return Value::num(std::floor(a(0)));
            case N_ceil: return Value::num(std::ceil(a(0)));
            case N_round: return Value::num(std::floor(a(0) + 0.5));
            case N_trunc: return Value::num(std::trunc(a(0)));
            case N_sign: { const double x = a(0); return Value::num(std::isnan(x) ? NAN : x > 0 ? 1 : x < 0 ? -1 : x); }
            case N_pow: return Value::num(std::pow(a(0), a(1)));
            case N_exp: return Value::num(std::exp(a(0)));
            case N_log: return Value::num(std::log(a(0)));
            case N_log2: return Value::num(std::log2(a(0)));
            case N_log10: return Value::num(std::log10(a(0)));
            case N_random: return Value::num(random01());
            case N_min: case N_max: case N_hypot: {
                double r = name == N_min ? INFINITY : name == N_max ? -INFINITY : 0;
                for (std::size_t k = 0; k < args.size(); ++k) {
                    const double x = a(k);
                    if (std::isnan(x)) return Value::num(NAN);
                    r = name == N_min ? std::min(r, x) : name == N_max ? std::max(r, x) : r + x * x;
                }
                return Value::num(name == N_hypot ? std::sqrt(r) : r);
            }
            default: (void)line; return Value{};
        }
    }

    // ----- the context -----
    // How many arguments each method needs at least, for a useful error
    // where the browser would quietly do nothing.
    static int minArgs(int name) {
        switch (name) {
            case N_scale: case N_moveTo: case N_lineTo: case N_isPointInStroke: return 2;
            case N_rotate: case N_measureText: case N_setLineDash: return 1;
            case N_translate: return 2;
            case N_transform: return 6;
            case N_fillRect: case N_strokeRect: case N_clearRect: case N_rect: case N_quadraticCurveTo:
            case N_createLinearGradient: case N_roundRect: return 4;
            case N_bezierCurveTo: case N_createRadialGradient: return 6;
            case N_arc: case N_arcTo: return 5;
            case N_ellipse: return 7;
            case N_fillText: case N_strokeText: case N_fillCircle: case N_strokeCircle: case N_createConicGradient: return 3;
            case N_isPointInPath: return 2;
            default: return 0;
        }
    }
    Value contextMethod(int name, std::vector<Value>& args, int line) {
        Canvas& c = *c_;
        if (static_cast<int>(args.size()) < minArgs(name))
            return fail(line, symbol(name) + "() needs at least " + std::to_string(minArgs(name)) + " arguments, got " + std::to_string(args.size()));
        const auto f = [&](std::size_t k) { return k < args.size() ? static_cast<float>(toNumber(args[k])) : 0.f; };
        // A browser ignores a drawing call with a non-finite number in it.
        const auto finite = [&](std::size_t from, std::size_t count) {
            for (std::size_t k = from; k < from + count && k < args.size(); ++k) if (!std::isfinite(toNumber(args[k]))) return false;
            return true;
        };
        const auto rule = [&](std::size_t k) { return k < args.size() && toText(args[k]) == "evenodd" ? "evenodd" : "nonzero"; };
        const auto pathArg = [&]() -> Path2D* { return !args.empty() && args[0].type == Value::Path ? &args[0].path() : nullptr; };
        switch (name) {
            case N_save: c.save(); ++saveDepth_; states_.push_back(state()); return Value{};
            case N_restore:
                if (saveDepth_ == 0) return Value{};   // the script's own state only
                c.restore(); --saveDepth_; states_.pop_back();
                return Value{};
            case N_reset:
                unwind();
                c.setTransform(base_);
                fillBackground(-1e5f, -1e5f, 2e5f, 2e5f);
                resetState();
                return Value{};
            case N_scale: if (finite(0, 2)) c.scale(f(0), f(1)); return Value{};
            case N_rotate: if (finite(0, 1)) c.rotate(f(0)); return Value{};
            case N_translate: if (finite(0, 2)) c.translate(f(0), f(1)); return Value{};
            case N_transform: if (finite(0, 6)) c.transform(f(0), f(1), f(2), f(3), f(4), f(5)); return Value{};
            case N_setTransform: case N_resetTransform: {
                // Relative to the script's canvas space, which is itself
                // placed (and scaled) inside the window.
                float m[6] = {1, 0, 0, 1, 0, 0};
                if (name == N_setTransform && args.size() >= 6) { if (!finite(0, 6)) return Value{}; for (int k = 0; k < 6; ++k) m[k] = f(static_cast<std::size_t>(k)); }
                const auto& b = base_;
                c.setTransform(b[0] * m[0] + b[2] * m[1], b[1] * m[0] + b[3] * m[1],
                               b[0] * m[2] + b[2] * m[3], b[1] * m[2] + b[3] * m[3],
                               b[0] * m[4] + b[2] * m[5] + b[4], b[1] * m[4] + b[3] * m[5] + b[5]);
                return Value{};
            }
            case N_fillRect: if (finite(0, 4)) c.fillRect(f(0), f(1), f(2), f(3)); return Value{};
            case N_strokeRect: if (finite(0, 4)) c.strokeRect(f(0), f(1), f(2), f(3)); return Value{};
            case N_clearRect: if (finite(0, 4)) fillBackground(f(0), f(1), f(2), f(3)); return Value{};
            case N_beginPath: c.beginPath(); return Value{};
            case N_closePath: c.closePath(); return Value{};
            case N_moveTo: if (finite(0, 2)) c.moveTo(f(0), f(1)); return Value{};
            case N_lineTo: if (finite(0, 2)) c.lineTo(f(0), f(1)); return Value{};
            case N_quadraticCurveTo: if (finite(0, 4)) c.quadraticCurveTo(f(0), f(1), f(2), f(3)); return Value{};
            case N_bezierCurveTo: if (finite(0, 6)) c.bezierCurveTo(f(0), f(1), f(2), f(3), f(4), f(5)); return Value{};
            case N_arc:
                if (f(2) < 0) return fail(line, "arc: the radius is negative");
                if (finite(0, 5)) c.arc(f(0), f(1), f(2), f(3), f(4), args.size() > 5 && truthy(args[5]));
                return Value{};
            case N_arcTo:
                if (f(4) < 0) return fail(line, "arcTo: the radius is negative");
                if (finite(0, 5)) c.arcTo(f(0), f(1), f(2), f(3), f(4));
                return Value{};
            case N_ellipse:
                if (f(2) < 0 || f(3) < 0) return fail(line, "ellipse: a radius is negative");
                if (finite(0, 7)) c.ellipse(f(0), f(1), f(2), f(3), f(4), f(5), f(6), args.size() > 7 && truthy(args[7]));
                return Value{};
            case N_rect: if (finite(0, 4)) c.rect(f(0), f(1), f(2), f(3)); return Value{};
            case N_roundRect: {
                if (!finite(0, 4)) return Value{};
                std::vector<Path2D::CornerRadius> radii;
                if (!radiiOf(args, 4, radii, line)) return Value{};
                c.roundRect(f(0), f(1), f(2), f(3), radii);
                return Value{};
            }
            case N_fill:
                if (Path2D* p = pathArg()) c.fill(*p, rule(1));
                else c.fill(rule(0));
                return Value{};
            case N_stroke:
                if (Path2D* p = pathArg()) c.stroke(*p); else c.stroke();
                return Value{};
            case N_clip:
                if (Path2D* p = pathArg()) c.clip(*p, rule(1)); else c.clip(rule(0));
                return Value{};
            case N_isPointInPath: case N_isPointInStroke: {
                // The point is in canvas coordinates: the script's, mapped
                // into the real canvas the same way its drawing is.
                const std::size_t at = pathArg() ? 1 : 0;
                if (args.size() < at + 2) return fail(line, symbol(name) + "() needs x and y");
                const float x = f(at), y = f(at + 1);
                const auto& b = base_;
                const float px = b[0] * x + b[2] * y + b[4], py = b[1] * x + b[3] * y + b[5];
                bool in;
                if (name == N_isPointInPath) in = pathArg() ? c.isPointInPath(*pathArg(), px, py, rule(3)) : c.isPointInPath(px, py, rule(2));
                else in = pathArg() ? c.isPointInStroke(*pathArg(), px, py) : c.isPointInStroke(px, py);
                return Value::boolean(in);
            }
            case N_fillText: case N_strokeText: {
                if (!finite(1, 2)) return Value{};
                const float maxWidth = args.size() > 3 ? f(3) : -1.f;
                if (name == N_fillText) c.fillText(toText(args[0]), f(1), f(2), maxWidth);
                else c.strokeText(toText(args[0]), f(1), f(2), maxWidth);
                return Value{};
            }
            case N_measureText: {
                const TextMetrics m = c.measureTextMetrics(toText(args[0]));
                Value o = makeObject();
                auto& map = o.obj();
                map["width"] = Value::num(m.width);
                map["actualBoundingBoxLeft"] = Value::num(m.actualBoundingBoxLeft);
                map["actualBoundingBoxRight"] = Value::num(m.actualBoundingBoxRight);
                map["actualBoundingBoxAscent"] = Value::num(m.actualBoundingBoxAscent);
                map["actualBoundingBoxDescent"] = Value::num(m.actualBoundingBoxDescent);
                map["fontBoundingBoxAscent"] = Value::num(m.fontBoundingBoxAscent);
                map["fontBoundingBoxDescent"] = Value::num(m.fontBoundingBoxDescent);
                return o;
            }
            case N_createLinearGradient: case N_createRadialGradient: case N_createConicGradient: {
                CanvasGradient g;
                if (name == N_createLinearGradient) g = c.createLinearGradient(f(0), f(1), f(2), f(3));
                else if (name == N_createRadialGradient) {
                    if (f(2) < 0 || f(5) < 0) return fail(line, "createRadialGradient: a radius is negative");
                    g = c.createRadialGradient(f(0), f(1), f(2), f(3), f(4), f(5));
                } else g = c.createConicGradient(f(0), f(1), f(2));
                if (!g.valid()) return fail(line, symbol(name) + "(): the numbers must be finite");
                Value v = Value::of(Value::Gradient);
                v.ref = std::make_shared<CanvasGradient>(g);
                return v;
            }
            case N_setLineDash: {
                if (args[0].type != Value::Array) return fail(line, "setLineDash takes an array, like [10, 5]");
                std::vector<float> dash;
                for (const Value& v : args[0].arr()) {
                    const double d = toNumber(v);
                    if (!std::isfinite(d) || d < 0) return Value{};   // ignored, as in the browser
                    dash.push_back(static_cast<float>(d));
                }
                if (dash.size() % 2) { const std::size_t k = dash.size(); for (std::size_t i = 0; i < k; ++i) dash.push_back(dash[i]); }
                c.setLineDash(dash);
                state().dash = dash;
                return Value{};
            }
            case N_getLineDash: {
                std::vector<Value> out;
                for (float d : state().dash) out.push_back(Value::num(d));
                return makeArray(std::move(out));
            }
            case N_beginLayer: c.beginLayer(); ++layerDepth_; states_.push_back(state()); return Value{};
            case N_endLayer:
                if (layerDepth_ == 0) return Value{};
                c.endLayer(); --layerDepth_; states_.pop_back();
                return Value{};
            case N_fillCircle: if (finite(0, 3)) c.fillCircle(f(0), f(1), f(2)); return Value{};
            case N_strokeCircle: if (finite(0, 3)) c.strokeCircle(f(0), f(1), f(2)); return Value{};
            case N_drawImage: case N_createPattern: case N_getImageData: case N_putImageData:
                return fail(line, symbol(name) + "() is not available in the playground: it has no images");
            default: return fail(line, "the context has no method " + symbol(name) + "()");
        }
    }
    bool radiiOf(const std::vector<Value>& args, std::size_t at, std::vector<Path2D::CornerRadius>& radii, int line) {
        if (args.size() <= at) { radii.push_back(Path2D::CornerRadius(0)); return true; }
        const Value& r = args[at];
        std::vector<Value> list = r.type == Value::Array ? r.arr() : std::vector<Value>{r};
        if (list.empty() || list.size() > 4) { fail(line, "roundRect takes 1 to 4 radii"); return false; }
        for (const Value& v : list) {
            const double d = toNumber(v);
            if (!std::isfinite(d)) return false;
            if (d < 0) { fail(line, "roundRect: a radius is negative"); return false; }
            radii.push_back(Path2D::CornerRadius(static_cast<float>(d)));
        }
        return true;
    }
    // clearRect: the canvas has no transparent pixels to make here (it is a
    // window), so the box is painted with what is behind the script's canvas.
    void fillBackground(float x, float y, float w, float h) {
        Canvas& c = *c_;
        c.save();
        c.setGlobalAlpha(1); c.setGlobalCompositeOperation("source-over"); c.setFilter("none");
        c.setShadow(Color{0, 0, 0, 0}, 0, 0, 0);
        c.setFillStyle(in_.background);
        c.fillRect(x, y, w, h);
        c.restore();
    }
    Value pathMethod(Path2D& p, int name, std::vector<Value>& args, int line) {
        if (static_cast<int>(args.size()) < minArgs(name) && name != N_addPath)
            return fail(line, "Path2D." + symbol(name) + "() needs at least " + std::to_string(minArgs(name)) + " arguments");
        const auto f = [&](std::size_t k) { return k < args.size() ? static_cast<float>(toNumber(args[k])) : 0.f; };
        switch (name) {
            case N_moveTo: p.moveTo(f(0), f(1)); return Value{};
            case N_lineTo: p.lineTo(f(0), f(1)); return Value{};
            case N_closePath: p.closePath(); return Value{};
            case N_quadraticCurveTo: p.quadraticCurveTo(f(0), f(1), f(2), f(3)); return Value{};
            case N_bezierCurveTo: p.bezierCurveTo(f(0), f(1), f(2), f(3), f(4), f(5)); return Value{};
            case N_arc: p.arc(f(0), f(1), f(2), f(3), f(4), args.size() > 5 && truthy(args[5])); return Value{};
            case N_arcTo: p.arcTo(f(0), f(1), f(2), f(3), f(4)); return Value{};
            case N_ellipse: p.ellipse(f(0), f(1), f(2), f(3), f(4), f(5), f(6), args.size() > 7 && truthy(args[7])); return Value{};
            case N_rect: p.rect(f(0), f(1), f(2), f(3)); return Value{};
            case N_roundRect: {
                std::vector<Path2D::CornerRadius> radii;
                if (radiiOf(args, 4, radii, line)) p.roundRect(f(0), f(1), f(2), f(3), radii);
                return Value{};
            }
            case N_addPath:
                if (args.empty() || args[0].type != Value::Path) return fail(line, "addPath takes a Path2D");
                p.addPath(args[0].path());
                return Value{};
            default: return fail(line, "Path2D has no method " + symbol(name) + "()");
        }
    }
};

}  // namespace playground
