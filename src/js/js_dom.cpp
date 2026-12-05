#ifndef NOMINMAX
#define NOMINMAX
#endif
// merOS Shield - merJS : DOM bağlantıları (document, element, olaylar, window, location, storage...)
#include <algorithm>
#include <cmath>
#include <list>
#include <random>
#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#pragma comment(lib, "bcrypt.lib")
#endif
#include "../css.h"
#include "../style.h"
#include "../dom.h"
#include "../net.h"
#include "../url.h"
#include "../util.h"
#include "../video_decoder.h"
#include "../i18n.h"
#include "js_ast.h"

namespace mer {
namespace js {

namespace {

#define A(i) (args.size() > (i) ? args[i] : Value())
#define NATIVE(name) Value name(Runtime& rt, Obj* self, const Value& thisV, std::vector<Value>& args)
#define UNUSED (void)self; (void)thisV; (void)args; (void)rt

bool IsCallable(const Value& v) { return v.IsObj() && v.o->IsCallable(); }

Node* N(Runtime& rt, const Value& v) {
    if (v.IsObj() && v.o->cls == Cls::Node && v.o->x && v.o->x->node) return v.o->x->node;
    rt.Throw(L"TypeError", L"Illegal invocation");
}
Node* NOpt(const Value& v) {
    if (v.IsObj() && v.o->cls == Cls::Node && v.o->x) return v.o->x->node;
    return nullptr;
}
Value W(Runtime& rt, Node* n) { return n ? Value::O(rt.WrapNode(n)) : Value::Null_(); }

Document& Doc(Runtime& rt) {
    if (!rt.doc) rt.Throw(L"Error", L"No document");
    return *rt.doc;
}

void Dirty(Runtime& rt) { rt.dirty = true; }

template <class F>
void ForEachElem(Node* root, bool includeRoot, F f) {
    std::vector<Node*> st;
    if (includeRoot) st.push_back(root);
    else for (size_t i = root->kids.size(); i-- > 0;) st.push_back(root->kids[i].get());
    while (!st.empty()) {
        Node* c = st.back();
        st.pop_back();
        if (c->kind == Node::Elem && !f(c)) return;
        for (size_t i = c->kids.size(); i-- > 0;) st.push_back(c->kids[i].get());
    }
}

const std::vector<Selector>& Selectors(Runtime& rt, const std::wstring& text) {
    static thread_local std::list<std::pair<std::wstring, std::vector<Selector>>> cache;
    for (auto it = cache.begin(); it != cache.end(); ++it)
        if (it->first == text) { cache.splice(cache.begin(), cache, it); return cache.front().second; }
    std::vector<Selector> sel;
    if (!ParseSelectorList(text, sel)) rt.Throw(L"SyntaxError", L"'" + text + L"' is not a valid selector (merJS)");
    cache.emplace_front(text, std::move(sel));
    if (cache.size() > 200) cache.pop_back();
    return cache.front().second;
}

bool MatchesAny(const std::vector<Selector>& sel, const Node* n) {
    for (auto& s : sel) if (Matches(s, n)) return true;
    return false;
}

// ---- Custom Elements ileri bildirimleri ----
void CEAttr(Runtime& rt, Node* n, const std::wstring& name, const Value& oldV, const Value& newV);
void CEInserted(Runtime& rt, Node* n, bool upgradeDisconnected);
void CERemoved(Runtime& rt, Node* n);
void SlotChangeFor(Runtime& rt, Node* lightChild);
int CEDefFor(Runtime& rt, const std::wstring& name);
void CEUpgrade(Runtime& rt, Node* e, int di);
void MONotify(Runtime& rt, Node* target, uint8_t kind, const std::wstring& attrName, const Value& oldV,
              Node* added, Node* removed, Node* prev, Node* next);
void MOChild(Runtime& rt, Node* parent, Node* added, Node* removed, Node* prev, Node* next);
void MOInserted(Runtime& rt, Node* n);
void MOChar(Runtime& rt, Node* n, const std::wstring& old);
Node* Sibling(Node* n, int dir, bool elemOnly);

void SetAttr(Runtime& rt, Node* n, const std::wstring& name, const std::wstring& value) {
    std::wstring k = ToLower(name);
    for (auto& a : n->attrs) if (a.first == k) {
        std::wstring old = a.second;
        a.second = value;
        SyncAttrCache(n);
        if (!rt.moRegs.empty()) MONotify(rt, n, 2, k, Value::S(old), nullptr, nullptr, nullptr, nullptr);
        if (n->ceState == 1) CEAttr(rt, n, k, Value::S(old), Value::S(value));
        return;
    }
    if (n->attrs.size() < 256) n->attrs.emplace_back(k, value);
    SyncAttrCache(n);
    if (!rt.moRegs.empty()) MONotify(rt, n, 2, k, Value::Null_(), nullptr, nullptr, nullptr, nullptr);
    if (n->ceState == 1) CEAttr(rt, n, k, Value::Null_(), Value::S(value));
}
void RemoveAttr(Runtime& rt, Node* n, const std::wstring& name) {
    std::wstring k = ToLower(name);
    for (size_t i = 0; i < n->attrs.size(); i++) if (n->attrs[i].first == k) {
        std::wstring old = n->attrs[i].second;
        n->attrs.erase(n->attrs.begin() + long(i));
        SyncAttrCache(n);
        if (!rt.moRegs.empty()) MONotify(rt, n, 2, k, Value::S(old), nullptr, nullptr, nullptr, nullptr);
        if (n->ceState == 1) CEAttr(rt, n, k, Value::S(old), Value::Null_());
        return;
    }
    SyncAttrCache(n);
}

// Agactan cikarma + disconnectedCallback / slotchange
void RemoveNodeCE(Runtime& rt, Document& d, Node* n) {
    SlotChangeFor(rt, n);
    Node* par = n->parent;
    Node* prev = (par && !rt.moRegs.empty()) ? Sibling(n, -1, false) : nullptr;
    Node* next = (par && !rt.moRegs.empty()) ? Sibling(n, 1, false) : nullptr;
    RemoveNode(d, n);
    CERemoved(rt, n);
    if (par) MOChild(rt, par, nullptr, n, prev, next);
}

Node* ToNodeArg(Runtime& rt, const Value& v) {
    if (Node* n = NOpt(v)) return n;
    // dize -> metin dugumu (append/prepend icin)
    return NewNode(Doc(rt), Node::Text, rt.ToStr(v));
}

Node* FindChildElem(Node* n, const wchar_t* name) {
    if (!n) return nullptr;
    for (auto& k : n->kids) if (k->kind == Node::Elem && k->name == name) return k.get();
    return nullptr;
}
Node* HtmlElem(Runtime& rt, Node* root = nullptr) { return FindChildElem(root ? root : Doc(rt).root.get(), L"html"); }
Node* BodyElem(Runtime& rt, Node* root = nullptr) {
    Node* r = root ? root : Doc(rt).root.get();
    Node* b = FindChildElem(HtmlElem(rt, r), L"body");
    if (!b) ForEachElem(r, false, [&](Node* e) { if (e->name == L"body") { b = e; return false; } return true; });
    return b;
}
Node* HeadElem(Runtime& rt, Node* root = nullptr) { return FindChildElem(HtmlElem(rt, root), L"head"); }

void AfterInsert(Runtime& rt, Node* n);
Obj* MakeEvent(Runtime& rt, const std::wstring& type, bool bubbles, bool cancelable);
void DispatchSimpleToObj(Runtime& rt, Obj* target, const std::wstring& type);
void OnMediaSrcChanged(Runtime& rt, Node* n, const std::wstring& srcVal, const Value& videoElemVal);

// Eklenen dugum ya da torunlarindaki <script>'leri calistir
void RunInsertedScripts(Runtime& rt, Node* n) {
    std::vector<Node*> scripts;
    if (n->kind == Node::Elem && n->name == L"script") scripts.push_back(n);
    else ForEachElem(n, false, [&](Node* e) { if (e->name == L"script") scripts.push_back(e); return true; });
    for (Node* s : scripts) {
        if (s->Attr(L"data-merjs-ran")) continue;
        if (!s->Attr(L"src") && Trim(TextContent(s)).empty()) continue;
        SetAttr(rt, s, L"data-merjs-ran", L"1");
        std::wstring type = s->Attr(L"type") ? ToLower(Trim(*s->Attr(L"type"))) : L"";
        if (!type.empty() && type != L"text/javascript" && type != L"application/javascript" && type != L"module" && type != L"text/ecmascript") continue;
        if (type == L"module") {
            if (auto* src = s->Attr(L"src")) {
                std::wstring u = rt.host ? rt.host->Resolve(*src) : *src;
                rt.LoadModule(u, s);
            } else {
                std::wstring base = rt.host ? rt.host->Resolve(L"") : L"";
                rt.RunModule(TextContent(s), base, s);
            }
            continue;
        }
        if (auto* src = s->Attr(L"src")) {
            if (rt.host) rt.host->RequestScript(s, rt.host->Resolve(*src));
        } else {
            rt.RunScript(TextContent(s), L"inline-dinamik", s);
        }
    }
}

void AfterInsert(Runtime& rt, Node* n) {
    Dirty(rt);
    // yalnizca belgeye bagli dugumlerde betik calistir
    if (Contains(Doc(rt).root.get(), n)) {
        RunInsertedScripts(rt, n);
        if (n->kind == Node::Text && n->parent && n->parent->name == L"script" && !n->parent->Attr(L"data-merjs-ran")) RunInsertedScripts(rt, n->parent);
    }
    CEInserted(rt, n, false);
    SlotChangeFor(rt, n);
    MOInserted(rt, n);
    if (Contains(Doc(rt).root.get(), n)) MediaScan(rt, n);
}

std::vector<Node*> FragmentKids(Node* n) {
    std::vector<Node*> out;
    if (n->kind == Node::Elem && n->name == L"#fragment") for (auto& k : n->kids) out.push_back(k.get());
    else out.push_back(n);
    return out;
}

bool InsertNodes(Runtime& rt, Node* parent, std::vector<Node*> nodes, Node* ref) {
    bool ok = true;
    for (Node* c : nodes) {
        if (Contains(c, parent)) rt.Throw(L"Error", L"HierarchyRequestError: The new child element contains the parent.");
        Node* oldPar = rt.moRegs.empty() ? nullptr : c->parent;
        Node* oPrev = oldPar ? Sibling(c, -1, false) : nullptr;
        Node* oNext = oldPar ? Sibling(c, 1, false) : nullptr;
        if (oldPar) SlotChangeFor(rt, c);
        if (!InsertBefore(Doc(rt), parent, c, ref)) { ok = false; continue; }
        if (oldPar) MOChild(rt, oldPar, nullptr, c, oPrev, oNext);
        AfterInsert(rt, c);
    }
    return ok;
}

// ---------------- Node ----------------

NATIVE(Node_nodeType) {
    UNUSED;
    Node* n = N(rt, thisV);
    if (n->kind == Node::Text) return Value::N(3);
    if (n->kind == Node::Comment) return Value::N(8);
    if (n->kind == Node::Doc) return Value::N(9);
    if (n->name == L"#fragment" || n->kind == Node::Shadow) return Value::N(11);
    return Value::N(1);
}
NATIVE(Node_nodeName) {
    UNUSED;
    Node* n = N(rt, thisV);
    if (n->kind == Node::Text) return Value::S(L"#text");
    if (n->kind == Node::Comment) return Value::S(L"#comment");
    if (n->kind == Node::Doc) return Value::S(L"#document");
    if (n->name == L"#fragment" || n->kind == Node::Shadow) return Value::S(L"#document-fragment");
    std::wstring u = n->name;
    for (auto& c : u) if (c >= L'a' && c <= L'z') c = wchar_t(c - 32);
    return Value::S(u);
}
NATIVE(Node_nodeValue) { UNUSED; Node* n = N(rt, thisV); return (n->kind == Node::Text || n->kind == Node::Comment) ? Value::S(n->text) : Value::Null_(); }
NATIVE(Node_setNodeValue) {
    UNUSED;
    Node* n = N(rt, thisV);
    if (n->kind == Node::Text || n->kind == Node::Comment) {
        std::wstring old = n->text;
        n->text = A(0).t == Value::Null ? L"" : rt.ToStr(A(0));
        if (n->kind == Node::Text) Dirty(rt);
        MOChar(rt, n, old);
    }
    return Value();
}
NATIVE(Node_textContent) {
    UNUSED;
    Node* n = N(rt, thisV);
    if (n->kind == Node::Doc) return Value::Null_();
    if (n->kind == Node::Comment) return Value::S(n->text);
    return Value::S(TextContent(n));
}
NATIVE(Node_setTextContent) {
    UNUSED;
    Node* n = N(rt, thisV);
    std::wstring t = A(0).IsNullish() ? L"" : rt.ToStr(A(0));
    if (n->kind == Node::Text || n->kind == Node::Comment) {
        std::wstring old = n->text;
        n->text = t;
        if (n->kind == Node::Text) Dirty(rt);
        MOChar(rt, n, old);
        return Value();
    }
    while (!n->kids.empty()) RemoveNodeCE(rt, Doc(rt), n->kids.back().get());
    if (!t.empty()) {
        Node* tn = NewNode(Doc(rt), Node::Text, t);
        AppendChild(Doc(rt), n, tn);
        MOInserted(rt, tn);
        if (n->name == L"script" && Contains(Doc(rt).root.get(), n) && !n->Attr(L"data-merjs-ran")) RunInsertedScripts(rt, n);
    }
    Dirty(rt);
    return Value();
}
NATIVE(Node_parentNode) { UNUSED; Node* n = N(rt, thisV); return W(rt, n->parent); }
NATIVE(Node_parentElement) { UNUSED; Node* n = N(rt, thisV); return (n->parent && n->parent->kind == Node::Elem) ? W(rt, n->parent) : Value::Null_(); }
NATIVE(Node_childNodes) {
    UNUSED;
    Node* n = N(rt, thisV);
    std::vector<Value> v;
    for (auto& k : n->kids) v.push_back(W(rt, k.get()));
    return Value::O(rt.NewArrayFrom(v));
}
NATIVE(Node_firstChild) { UNUSED; Node* n = N(rt, thisV); return n->kids.empty() ? Value::Null_() : W(rt, n->kids.front().get()); }
NATIVE(Node_lastChild) { UNUSED; Node* n = N(rt, thisV); return n->kids.empty() ? Value::Null_() : W(rt, n->kids.back().get()); }
Node* Sibling(Node* n, int dir, bool elemOnly) {
    if (!n->parent) return nullptr;
    auto& k = n->parent->kids;
    for (size_t i = 0; i < k.size(); i++) {
        if (k[i].get() != n) continue;
        long j = long(i) + dir;
        while (j >= 0 && j < long(k.size())) {
            if (!elemOnly || k[size_t(j)]->kind == Node::Elem) return k[size_t(j)].get();
            j += dir;
        }
        return nullptr;
    }
    return nullptr;
}
NATIVE(Node_nextSibling) { UNUSED; return W(rt, Sibling(N(rt, thisV), 1, false)); }
NATIVE(Node_previousSibling) { UNUSED; return W(rt, Sibling(N(rt, thisV), -1, false)); }
NATIVE(Node_nextElementSibling) { UNUSED; return W(rt, Sibling(N(rt, thisV), 1, true)); }
NATIVE(Node_previousElementSibling) { UNUSED; return W(rt, Sibling(N(rt, thisV), -1, true)); }
// <template>.content icindeki dugumler ayri, etkisiz bir belgeye aittir (tarayicilardaki gibi):
// orada olusturulan/kopyalanan ozel ogeler yukseltilmez.
bool InTemplateContent(Runtime& rt, const Node* n) {
    if (rt.templateFragments.empty()) return false;
    const Node* top = n;
    for (int g = 0; top->parent && g < 100000; g++) top = top->parent;
    return rt.templateFragments.count(const_cast<Node*>(top)) > 0;
}
Node* TemplateDoc(Runtime& rt) {
    if (!rt.templateDoc) {
        std::unique_ptr<Node> d(new Node());
        d->kind = Node::Doc;
        d->id = Doc(rt).count++;
        rt.templateDoc = d.get();
        Doc(rt).detached.push_back(std::move(d));
    }
    return rt.templateDoc;
}
NATIVE(Node_ownerDocument) {
    UNUSED;
    Node* n = N(rt, thisV);
    if (n->kind == Node::Doc) return Value::Null_();
    if (InTemplateContent(rt, n)) return W(rt, TemplateDoc(rt));
    return W(rt, Doc(rt).root.get());
}
NATIVE(Node_isConnected) { UNUSED; return Value::B(Contains(Doc(rt).root.get(), N(rt, thisV))); }
NATIVE(Node_hasChildNodes) { UNUSED; return Value::B(!N(rt, thisV)->kids.empty()); }
NATIVE(Node_contains) { UNUSED; Node* o = NOpt(A(0)); return Value::B(o && ContainsLight(N(rt, thisV), o)); }
NATIVE(Node_getRootNode) {
    UNUSED;
    Node* n = N(rt, thisV);
    bool composed = A(0).IsObj() && rt.Truthy(rt.Get(A(0), L"composed"));
    for (int g = 0; g < 100000; g++) {
        if (n->parent) n = n->parent;
        else if (composed && n->kind == Node::Shadow && n->host) n = n->host;
        else break;
    }
    return W(rt, n);
}
NATIVE(Node_appendChild) {
    UNUSED;
    Node* p = N(rt, thisV);
    Node* c = NOpt(A(0));
    if (!c) rt.Throw(L"TypeError", L"Failed to execute 'appendChild' on 'Node': parameter 1 is not of type 'Node'.");
    InsertNodes(rt, p, FragmentKids(c), nullptr);
    return A(0);
}
NATIVE(Node_insertBefore) {
    UNUSED;
    Node* p = N(rt, thisV);
    Node* c = NOpt(A(0));
    if (!c) rt.Throw(L"TypeError", L"Failed to execute 'insertBefore' on 'Node': parameter 1 is not of type 'Node'.");
    Node* ref = NOpt(A(1));
    if (ref && ref->parent != p) rt.Throw(L"Error", L"NotFoundError: The node before which the new node is to be inserted is not a child of this node.");
    InsertNodes(rt, p, FragmentKids(c), ref);
    return A(0);
}
NATIVE(Node_removeChild) {
    UNUSED;
    Node* p = N(rt, thisV);
    Node* c = NOpt(A(0));
    if (!c || c->parent != p) rt.Throw(L"Error", L"NotFoundError: The node to be removed is not a child of this node.");
    RemoveNodeCE(rt, Doc(rt), c);
    Dirty(rt);
    return A(0);
}
NATIVE(Node_replaceChild) {
    UNUSED;
    Node* p = N(rt, thisV);
    Node* nw = NOpt(A(0));
    Node* old = NOpt(A(1));
    if (!nw || !old || old->parent != p) rt.Throw(L"Error", L"NotFoundError: The node to be replaced is not a child of this node.");
    InsertNodes(rt, p, FragmentKids(nw), old);
    RemoveNodeCE(rt, Doc(rt), old);
    Dirty(rt);
    return A(1);
}
Node* Clone(Runtime& rt, const Node* n, bool deep) {
    bool txt = n->kind == Node::Text || n->kind == Node::Comment;
    Node* c = NewNode(Doc(rt), txt ? n->kind : Node::Elem, txt ? n->text : n->name);
    if (n->kind == Node::Elem) {
        c->name = n->name;
        c->attrs = n->attrs;
        SyncAttrCache(c);
        if (deep) for (auto& k : n->kids) AppendChild(Doc(rt), c, Clone(rt, k.get(), true));
        // <template> kopyalanirken .content da kopyalanir (spesifikasyon)
        if (deep && n->name == L"template") {
            auto it = rt.templateContent.find(const_cast<Node*>(n));
            if (it != rt.templateContent.end() && it->second) {
                Node* src = it->second;
                Node* f = NewNode(Doc(rt), Node::Elem, L"#fragment");
                rt.templateFragments[f] = true;
                for (auto& k : src->kids) AppendChild(Doc(rt), f, Clone(rt, k.get(), true));
                rt.templateContent[c] = f;
            }
        }
        // tanimli ozel ogenin kopyasi da yukseltilir
        if (c->name.find(L'-') != std::wstring::npos && CEDefFor(rt, c->name) >= 0 && !InTemplateContent(rt, n)) {
            CEReaction r;
            r.kind = 0;
            r.node = c;
            rt.ceQueue.push_back(r);
        }
    }
    return c;
}
NATIVE(Node_cloneNode) { UNUSED; return W(rt, Clone(rt, N(rt, thisV), rt.Truthy(A(0)))); }

// ---------------- Element ----------------

NATIVE(El_tagName) { UNUSED; return Node_nodeName(rt, self, thisV, args); }
NATIVE(El_localName) { UNUSED; return Value::S(N(rt, thisV)->name); }
NATIVE(El_id) { UNUSED; return Value::S(N(rt, thisV)->idAttr); }
NATIVE(El_setId) { UNUSED; SetAttr(rt, N(rt, thisV), L"id", rt.ToStr(A(0))); Dirty(rt); return Value(); }
NATIVE(El_className) { UNUSED; auto* c = N(rt, thisV)->Attr(L"class"); return Value::S(c ? *c : L""); }
NATIVE(El_setClassName) { UNUSED; SetAttr(rt, N(rt, thisV), L"class", rt.ToStr(A(0))); Dirty(rt); return Value(); }
NATIVE(El_getAttribute) { UNUSED; auto* v = N(rt, thisV)->Attr(ToLower(rt.ToStr(A(0))).c_str()); return v ? Value::S(*v) : Value::Null_(); }
NATIVE(El_setAttribute) {
    UNUSED;
    Node* n = N(rt, thisV);
    std::wstring name = ToLower(rt.ToStr(A(0)));
    if (name.empty() || name.find_first_of(L" \"'>/=") != std::wstring::npos) rt.Throw(L"Error", L"InvalidCharacterError: invalid attribute name");
    SetAttr(rt, n, name, rt.ToStr(A(1)));
    if (name == L"value") n->dirtyValue = false;
    Dirty(rt);
    if (name == L"src" && n->name == L"script" && Contains(Doc(rt).root.get(), n) && !n->Attr(L"data-merjs-ran")) RunInsertedScripts(rt, n);
    if (name == L"src" && (n->name == L"video" || n->name == L"audio")) OnMediaSrcChanged(rt, n, rt.ToStr(A(1)), thisV);
    return Value();
}
NATIVE(El_removeAttribute) {
    UNUSED;
    Node* n = N(rt, thisV);
    std::wstring name = ToLower(rt.ToStr(A(0)));
    RemoveAttr(rt, n, name);
    Dirty(rt);
    if (name == L"src" && (n->name == L"video" || n->name == L"audio")) MediaSrcChanged(rt, n);
    return Value();
}
NATIVE(El_hasAttribute) { UNUSED; return Value::B(N(rt, thisV)->Attr(ToLower(rt.ToStr(A(0))).c_str()) != nullptr); }
NATIVE(El_hasAttributes) { UNUSED; return Value::B(!N(rt, thisV)->attrs.empty()); }
NATIVE(El_toggleAttribute) {
    UNUSED;
    Node* n = N(rt, thisV);
    std::wstring k = ToLower(rt.ToStr(A(0)));
    bool has = n->Attr(k.c_str()) != nullptr;
    bool want = A(1).IsUndef() ? !has : rt.Truthy(A(1));
    if (want && !has) SetAttr(rt, n, k, L"");
    if (!want && has) RemoveAttr(rt, n, k);
    Dirty(rt);
    return Value::B(want);
}
NATIVE(El_getAttributeNames) {
    UNUSED;
    std::vector<Value> v;
    for (auto& a : N(rt, thisV)->attrs) v.push_back(Value::S(a.first));
    return Value::O(rt.NewArrayFrom(v));
}
NATIVE(El_attributes) {
    UNUSED;
    std::vector<Value> v;
    for (auto& a : N(rt, thisV)->attrs) {
        Obj* o = rt.NewObject();
        rt.DefineData(o, L"name", Value::S(a.first));
        rt.DefineData(o, L"value", Value::S(a.second));
        v.push_back(Value::O(o));
    }
    return Value::O(rt.NewArrayFrom(v));
}
NATIVE(El_innerHTML) {
    UNUSED;
    Node* n = N(rt, thisV);
    if (n->name == L"template") {
        auto it = rt.templateContent.find(n);
        if (it != rt.templateContent.end() && n->kids.empty()) return Value::S(SerializeHTML(it->second, false));
    }
    return Value::S(SerializeHTML(n, false));
}
NATIVE(El_outerHTML) { UNUSED; return Value::S(SerializeHTML(N(rt, thisV), true)); }
NATIVE(El_setInnerHTML) {
    UNUSED;
    Node* n = N(rt, thisV);
    Document& d = Doc(rt);
    while (!n->kids.empty()) RemoveNodeCE(rt, d, n->kids.back().get());
    auto frag = ParseFragment(rt.ToStr(A(0)), d);
    std::vector<Node*> added;
    for (auto& f : frag) {
        f->parent = n;
        // innerHTML ile eklenen <script> calistirilmaz (tarayici davranisi)
        ForEachElem(f.get(), true, [](Node* e) { if (e->name == L"script") { e->attrs.emplace_back(L"data-merjs-ran", L"1"); } return true; });
        added.push_back(f.get());
        n->kids.push_back(std::move(f));
    }
    for (Node* a : added) { CEInserted(rt, a, true); SlotChangeFor(rt, a); MOInserted(rt, a); }
    Dirty(rt);
    return Value();
}
NATIVE(El_setOuterHTML) {
    UNUSED;
    Node* n = N(rt, thisV);
    if (!n->parent) return Value();
    Document& d = Doc(rt);
    auto frag = ParseFragment(rt.ToStr(A(0)), d);
    std::vector<Node*> raw;
    for (auto& f : frag) {
        ForEachElem(f.get(), true, [](Node* e) { if (e->name == L"script") { e->attrs.emplace_back(L"data-merjs-ran", L"1"); } return true; });
        raw.push_back(f.get());
        d.detached.push_back(std::move(f));
    }
    for (Node* r : raw) InsertBefore(d, n->parent, r, n);
    for (Node* r : raw) { CEInserted(rt, r, true); MOInserted(rt, r); }
    RemoveNodeCE(rt, d, n);
    Dirty(rt);
    return Value();
}
NATIVE(El_insertAdjacentHTML) {
    UNUSED;
    Node* n = N(rt, thisV);
    std::wstring pos = ToLower(rt.ToStr(A(0)));
    Document& d = Doc(rt);
    auto frag = ParseFragment(rt.ToStr(A(1)), d);
    std::vector<Node*> raw;
    for (auto& f : frag) {
        ForEachElem(f.get(), true, [](Node* e) { if (e->name == L"script") { e->attrs.emplace_back(L"data-merjs-ran", L"1"); } return true; });
        raw.push_back(f.get());
        d.detached.push_back(std::move(f));
    }
    if (pos == L"beforebegin") { if (n->parent) for (Node* r : raw) InsertBefore(d, n->parent, r, n); }
    else if (pos == L"afterbegin") { Node* first = n->kids.empty() ? nullptr : n->kids.front().get(); for (Node* r : raw) InsertBefore(d, n, r, first); }
    else if (pos == L"beforeend") { for (Node* r : raw) AppendChild(d, n, r); }
    else if (pos == L"afterend") { if (n->parent) { Node* nx = Sibling(n, 1, false); for (Node* r : raw) InsertBefore(d, n->parent, r, nx); } }
    else rt.Throw(L"SyntaxError", L"Invalid position for insertAdjacentHTML");
    for (Node* r : raw) { CEInserted(rt, r, true); MOInserted(rt, r); }
    Dirty(rt);
    return Value();
}
NATIVE(El_insertAdjacentElement) {
    UNUSED;
    Node* n = N(rt, thisV);
    std::wstring pos = ToLower(rt.ToStr(A(0)));
    Node* e = NOpt(A(1));
    if (!e) return Value::Null_();
    if (pos == L"beforebegin" && n->parent) InsertNodes(rt, n->parent, {e}, n);
    else if (pos == L"afterbegin") InsertNodes(rt, n, {e}, n->kids.empty() ? nullptr : n->kids.front().get());
    else if (pos == L"beforeend") InsertNodes(rt, n, {e}, nullptr);
    else if (pos == L"afterend" && n->parent) InsertNodes(rt, n->parent, {e}, Sibling(n, 1, false));
    return A(1);
}
NATIVE(El_children) {
    UNUSED;
    std::vector<Value> v;
    for (auto& k : N(rt, thisV)->kids) if (k->kind == Node::Elem) v.push_back(W(rt, k.get()));
    return Value::O(rt.NewArrayFrom(v));
}
NATIVE(El_childElementCount) {
    UNUSED;
    double c = 0;
    for (auto& k : N(rt, thisV)->kids) if (k->kind == Node::Elem) c++;
    return Value::N(c);
}
NATIVE(El_firstElementChild) { UNUSED; for (auto& k : N(rt, thisV)->kids) if (k->kind == Node::Elem) return W(rt, k.get()); return Value::Null_(); }
NATIVE(El_lastElementChild) {
    UNUSED;
    auto& k = N(rt, thisV)->kids;
    for (size_t i = k.size(); i-- > 0;) if (k[i]->kind == Node::Elem) return W(rt, k[i].get());
    return Value::Null_();
}
NATIVE(El_querySelector) {
    UNUSED;
    Node* n = N(rt, thisV);
    const std::vector<Selector> sel = Selectors(rt, rt.ToStr(A(0)));
    Node* found = nullptr;
    ForEachElem(n, false, [&](Node* e) { if (MatchesAny(sel, e)) { found = e; return false; } return true; });
    return W(rt, found);
}
NATIVE(El_querySelectorAll) {
    UNUSED;
    Node* n = N(rt, thisV);
    const std::vector<Selector> sel = Selectors(rt, rt.ToStr(A(0)));
    std::vector<Value> v;
    ForEachElem(n, false, [&](Node* e) { if (MatchesAny(sel, e)) v.push_back(W(rt, e)); return v.size() < 100000; });
    return Value::O(rt.NewArrayFrom(v));
}
NATIVE(El_getElementsByTagName) {
    UNUSED;
    Node* n = N(rt, thisV);
    std::wstring t = ToLower(rt.ToStr(A(0)));
    std::vector<Value> v;
    ForEachElem(n, false, [&](Node* e) { if (t == L"*" || e->name == t) v.push_back(W(rt, e)); return true; });
    return Value::O(rt.NewArrayFrom(v));
}
NATIVE(El_getElementsByClassName) {
    UNUSED;
    Node* n = N(rt, thisV);
    std::vector<std::wstring> want = SplitWS(rt.ToStr(A(0)));
    std::vector<Value> v;
    ForEachElem(n, false, [&](Node* e) {
        for (auto& w : want) { bool f = false; for (auto& c : e->classes) if (c == w) f = true; if (!f) return true; }
        if (!want.empty()) v.push_back(W(rt, e));
        return true;
    });
    return Value::O(rt.NewArrayFrom(v));
}
NATIVE(El_matches) { UNUSED; return Value::B(MatchesAny(Selectors(rt, rt.ToStr(A(0))), N(rt, thisV))); }
NATIVE(El_closest) {
    UNUSED;
    const std::vector<Selector> sel = Selectors(rt, rt.ToStr(A(0)));
    for (Node* p = N(rt, thisV); p; p = p->parent) if (p->kind == Node::Elem && MatchesAny(sel, p)) return W(rt, p);
    return Value::Null_();
}
NATIVE(El_append) {
    UNUSED;
    Node* n = N(rt, thisV);
    for (auto& a : args) InsertNodes(rt, n, FragmentKids(ToNodeArg(rt, a)), nullptr);
    return Value();
}
NATIVE(El_prepend) {
    UNUSED;
    Node* n = N(rt, thisV);
    Node* first = n->kids.empty() ? nullptr : n->kids.front().get();
    for (auto& a : args) InsertNodes(rt, n, FragmentKids(ToNodeArg(rt, a)), first);
    return Value();
}
NATIVE(El_before) {
    UNUSED;
    Node* n = N(rt, thisV);
    if (!n->parent) return Value();
    for (auto& a : args) InsertNodes(rt, n->parent, FragmentKids(ToNodeArg(rt, a)), n);
    return Value();
}
NATIVE(El_after) {
    UNUSED;
    Node* n = N(rt, thisV);
    if (!n->parent) return Value();
    Node* nx = Sibling(n, 1, false);
    for (auto& a : args) InsertNodes(rt, n->parent, FragmentKids(ToNodeArg(rt, a)), nx);
    return Value();
}
NATIVE(El_remove) { UNUSED; Node* n = N(rt, thisV); if (n->parent) { RemoveNodeCE(rt, Doc(rt), n); Dirty(rt); } return Value(); }
NATIVE(El_replaceWith) {
    UNUSED;
    Node* n = N(rt, thisV);
    if (!n->parent) return Value();
    Node* p = n->parent;
    for (auto& a : args) InsertNodes(rt, p, FragmentKids(ToNodeArg(rt, a)), n);
    RemoveNodeCE(rt, Doc(rt), n);
    Dirty(rt);
    return Value();
}

std::wstring AttrOr(Node* n, const wchar_t* a, const wchar_t* def = L"") { auto* v = n->Attr(a); return v ? *v : def; }

NATIVE(El_value) {
    UNUSED;
    Node* n = N(rt, thisV);
    if (n->dirtyValue) return Value::S(n->value);
    if (n->name == L"textarea") return Value::S(TextContent(n));
    if (n->name == L"select") {
        std::wstring v;
        bool found = false;
        ForEachElem(n, false, [&](Node* e) {
            if (e->name != L"option") return true;
            std::wstring ov = e->Attr(L"value") ? *e->Attr(L"value") : Trim(TextContent(e));
            if (!found) { v = ov; found = true; }
            if (e->Attr(L"selected")) { v = ov; return false; }
            return true;
        });
        return Value::S(v);
    }
    if (n->name == L"input" && ToLower(AttrOr(n, L"type")) == L"checkbox" && !n->Attr(L"value")) return Value::S(L"on");
    return Value::S(AttrOr(n, L"value"));
}
NATIVE(El_setValue) {
    UNUSED;
    Node* n = N(rt, thisV);
    n->value = A(0).IsNullish() ? L"" : rt.ToStr(A(0));
    n->dirtyValue = true;
    if (n->name == L"select") {
        ForEachElem(n, false, [&](Node* e) {
            if (e->name != L"option") return true;
            std::wstring ov = e->Attr(L"value") ? *e->Attr(L"value") : Trim(TextContent(e));
            if (ov == n->value) SetAttr(rt, e, L"selected", L""); else RemoveAttr(rt, e, L"selected");
            return true;
        });
    }
    Dirty(rt);
    return Value();
}
NATIVE(El_checked) { UNUSED; Node* n = N(rt, thisV); return Value::B(n->dirtyChecked ? n->checked : n->Attr(L"checked") != nullptr); }
NATIVE(El_setChecked) { UNUSED; Node* n = N(rt, thisV); n->checked = rt.Truthy(A(0)); n->dirtyChecked = true; Dirty(rt); return Value(); }
Value BoolAttrGet(Runtime& rt, const Value& thisV, const wchar_t* a) { return Value::B(N(rt, thisV)->Attr(a) != nullptr); }
void BoolAttrSet(Runtime& rt, const Value& thisV, const wchar_t* a, const Value& v) {
    Node* n = N(rt, thisV);
    if (rt.Truthy(v)) SetAttr(rt, n, a, L""); else RemoveAttr(rt, n, a);
    Dirty(rt);
}
NATIVE(El_disabled) { UNUSED; return BoolAttrGet(rt, thisV, L"disabled"); }
NATIVE(El_setDisabled) { UNUSED; BoolAttrSet(rt, thisV, L"disabled", A(0)); return Value(); }
NATIVE(El_hidden) { UNUSED; return BoolAttrGet(rt, thisV, L"hidden"); }
NATIVE(El_setHidden) { UNUSED; BoolAttrSet(rt, thisV, L"hidden", A(0)); return Value(); }
NATIVE(El_href) {
    UNUSED;
    Node* n = N(rt, thisV);
    auto* h = n->Attr(L"href");
    if (!h) return Value::S(L"");
    return Value::S(rt.host ? rt.host->Resolve(*h) : *h);
}
NATIVE(El_setHref) { UNUSED; SetAttr(rt, N(rt, thisV), L"href", rt.ToStr(A(0))); Dirty(rt); return Value(); }
NATIVE(El_src) {
    UNUSED;
    Node* n = N(rt, thisV);
    auto* h = n->Attr(L"src");
    if (!h) return Value::S(L"");
    return Value::S(rt.host ? rt.host->Resolve(*h) : *h);
}
NATIVE(El_setSrc) {
    UNUSED;
    Node* n = N(rt, thisV);
    SetAttr(rt, n, L"src", rt.ToStr(A(0)));
    Dirty(rt);
    if (n->name == L"script" && Contains(Doc(rt).root.get(), n) && !n->Attr(L"data-merjs-ran")) RunInsertedScripts(rt, n);
    if (n->name == L"video" || n->name == L"audio") OnMediaSrcChanged(rt, n, rt.ToStr(A(0)), thisV);
    return Value();
}
NATIVE(El_title) { UNUSED; return Value::S(AttrOr(N(rt, thisV), L"title")); }
NATIVE(El_setTitle) { UNUSED; SetAttr(rt, N(rt, thisV), L"title", rt.ToStr(A(0))); return Value(); }
NATIVE(El_type) { UNUSED; Node* n = N(rt, thisV); std::wstring t = ToLower(AttrOr(n, L"type", n->name == L"input" ? L"text" : n->name == L"button" ? L"submit" : L"")); return Value::S(t); }
NATIVE(El_setType) { UNUSED; SetAttr(rt, N(rt, thisV), L"type", rt.ToStr(A(0))); Dirty(rt); return Value(); }
NATIVE(El_name) { UNUSED; return Value::S(AttrOr(N(rt, thisV), L"name")); }
NATIVE(El_setName) { UNUSED; SetAttr(rt, N(rt, thisV), L"name", rt.ToStr(A(0))); return Value(); }
NATIVE(El_text) { UNUSED; return Value::S(TextContent(N(rt, thisV))); }
NATIVE(El_form) {
    UNUSED;
    for (Node* p = N(rt, thisV)->parent; p; p = p->parent) if (p->kind == Node::Elem && p->name == L"form") return W(rt, p);
    return Value::Null_();
}
NATIVE(El_namedItem) {
    UNUSED;
    if (args.empty() || args[0].IsUndef()) return Value::Null_();
    std::wstring key = rt.ToStr(args[0]);
    if (key.empty()) return Value::Null_();

    // 1) Eğer thisV bir Array ise (örn. form.elements.namedItem(name))
    if (thisV.IsObj() && thisV.o->cls == Cls::Array) {
        for (const auto& item : thisV.o->elems) {
            if (Node* e = NOpt(item)) {
                const std::wstring* nm = e->Attr(L"name");
                if ((nm && *nm == key) || e->idAttr == key) return item;
            }
        }
        return Value::Null_();
    }

    // 2) Eğer thisV bir DOM Node ise (örn. form.namedItem(name))
    Node* root = NOpt(thisV);
    if (!root) return Value::Null_();

    Node* found = nullptr;
    ForEachElem(root, false, [&](Node* e) {
        const std::wstring* nm = e->Attr(L"name");
        if ((nm && *nm == key) || e->idAttr == key) {
            found = e;
            return false;
        }
        return true;
    });

    return W(rt, found);
}
NATIVE(El_elements) {
    UNUSED;
    std::vector<Value> v;
    ForEachElem(N(rt, thisV), false, [&](Node* e) { if (e->name == L"input" || e->name == L"select" || e->name == L"textarea" || e->name == L"button") v.push_back(W(rt, e)); return true; });
    Obj* arr = rt.NewArrayFrom(v);
    rt.DefineMethod(arr, L"namedItem", El_namedItem, 1);
    for (auto& item : v) {
        if (Node* e = NOpt(item)) {
            if (auto* nm = e->Attr(L"name"); nm && !nm->empty() && !rt.HasProperty(arr, *nm)) {
                rt.DefineData(arr, *nm, item, false);
            }
            if (!e->idAttr.empty() && !rt.HasProperty(arr, e->idAttr)) {
                rt.DefineData(arr, e->idAttr, item, false);
            }
        }
    }
    return Value::O(arr);
}
NATIVE(El_submit) { UNUSED; if (rt.host) rt.host->SubmitForm(N(rt, thisV), nullptr); return Value(); }
NATIVE(El_reset) { UNUSED; ForEachElem(N(rt, thisV), false, [](Node* e) { e->dirtyValue = false; e->dirtyChecked = false; return true; }); Dirty(rt); return Value(); }
NATIVE(El_options) {
    UNUSED;
    std::vector<Value> v;
    ForEachElem(N(rt, thisV), false, [&](Node* e) { if (e->name == L"option") v.push_back(W(rt, e)); return true; });
    return Value::O(rt.NewArrayFrom(v));
}
NATIVE(El_selectedIndex) {
    UNUSED;
    double idx = -1, i = 0;
    ForEachElem(N(rt, thisV), false, [&](Node* e) { if (e->name != L"option") return true; if (idx < 0) idx = 0; if (e->Attr(L"selected")) { idx = i; return false; } i++; return true; });
    return Value::N(idx);
}
NATIVE(El_noop) { UNUSED; return Value(); }
NATIVE(El_zero) { UNUSED; return Value::N(0); }
NATIVE(El_contentDocument) {
    UNUSED;
    Node* n = NOpt(thisV);
    if (n && n->name == L"iframe") return W(rt, Doc(rt).root.get());
    return Value::Null_();
}
NATIVE(El_contentWindow) {
    UNUSED;
    Node* n = NOpt(thisV);
    if (n && n->name == L"iframe") return Value::O(rt.global);
    return Value::Null_();
}

NATIVE(Audio_ctor) {
    UNUSED;
    Node* n = NewNode(Doc(rt), Node::Elem, L"audio");
    if (!args.empty() && !A(0).IsUndef()) {
        SetAttr(rt, n, L"src", rt.ToStr(A(0)));
    }
    return W(rt, n);
}

// Blob
NATIVE(Blob_ctor) {
    UNUSED;
    Obj* proto = rt.blobProto;
    if (rt.nativeNewTarget) {
        Value p = rt.Get(Value::O(rt.nativeNewTarget), L"prototype");
        if (p.IsObj()) proto = p.o;
    }
    Obj* blob = rt.NewObject(proto ? proto : rt.objectProto);
    blob->X();
    blob->x->bufferData = std::make_shared<std::vector<uint8_t>>();

    Value parts = A(0);
    if (parts.IsObj()) {
        std::vector<Value> list;
        if (parts.o->cls == Cls::Array) list = parts.o->elems;
        else list = rt.IterateToList(parts);

        static constexpr size_t kMaxBlobBytes = 64u * 1024 * 1024;
        auto appendBytes = [&](const uint8_t* src, size_t len) {
            if (!src || len == 0) return;
            size_t oldSz = blob->x->bufferData->size();
            if (len > kMaxBlobBytes || oldSz > kMaxBlobBytes - len) {
                rt.Throw(L"Error", L"QuotaExceededError: Blob size limit exceeded");
            }
            blob->x->bufferData->resize(oldSz + len);
            memcpy(blob->x->bufferData->data() + oldSz, src, len);
        };
        for (auto& item : list) {
            if (item.IsStr()) {
                std::string u8 = ToUtf8(*item.s);
                appendBytes(reinterpret_cast<const uint8_t*>(u8.data()), u8.size());
            } else if (item.IsObj() && item.o->cls == Cls::ArrayBuffer && item.o->x && item.o->x->bufferData) {
                size_t bufSz = item.o->x->bufferData->size();
                size_t sz = std::min(item.o->x->byteLength, bufSz);
                appendBytes(item.o->x->bufferData->data(), sz);
            } else if (item.IsObj() && (item.o->cls == Cls::TypedArray || item.o->cls == Cls::DataView) && item.o->x && item.o->x->bufferData) {
                size_t bufSz = item.o->x->bufferData->size();
                size_t off = item.o->x->byteOffset;
                if (off <= bufSz) {
                    size_t sz = std::min(item.o->x->byteLength, bufSz - off);
                    appendBytes(item.o->x->bufferData->data() + off, sz);
                }
            } else if (item.IsObj() && rt.Get(item, L"\x02isBlob").b && item.o->x && item.o->x->bufferData) {
                auto& otherBuf = *item.o->x->bufferData;
                appendBytes(otherBuf.data(), otherBuf.size());
            } else {
                std::string u8 = ToUtf8(rt.ToStr(item));
                appendBytes(reinterpret_cast<const uint8_t*>(u8.data()), u8.size());
            }
        }
    }

    std::wstring type = L"";
    if (args.size() > 1 && A(1).IsObj()) {
        Value tVal = rt.Get(A(1), L"type");
        if (!tVal.IsUndef()) type = ToLower(rt.ToStr(tVal));
    }

    rt.DefineData(blob, L"size", Value::N(double(blob->x->bufferData->size())));
    rt.DefineData(blob, L"type", Value::S(type));
    rt.DefineData(blob, L"\x02isBlob", Value::B(true), false);
    return Value::O(blob);
}

NATIVE(BlobP_text) {
    UNUSED;
    if (!thisV.IsObj() || !thisV.o->x || !thisV.o->x->bufferData) rt.Throw(L"TypeError", L"Illegal invocation");
    Obj* p = rt.NewPromise();
    std::wstring s = FromUtf8(thisV.o->x->bufferData->data(), thisV.o->x->bufferData->size());
    rt.ResolvePromise(p, Value::S(s));
    return Value::O(p);
}

NATIVE(BlobP_arrayBuffer) {
    UNUSED;
    if (!thisV.IsObj() || !thisV.o->x || !thisV.o->x->bufferData) rt.Throw(L"TypeError", L"Illegal invocation");
    Obj* p = rt.NewPromise();
    Obj* ab = rt.NewArrayBufferFrom(thisV.o->x->bufferData->data(), thisV.o->x->bufferData->size());
    rt.ResolvePromise(p, Value::O(ab));
    return Value::O(p);
}

NATIVE(BlobP_slice) {
    UNUSED;
    if (!thisV.IsObj() || !thisV.o->x || !thisV.o->x->bufferData) rt.Throw(L"TypeError", L"Illegal invocation");
    auto& data = *thisV.o->x->bufferData;
    int64_t len = int64_t(data.size());
    int64_t b = A(0).IsUndef() ? 0 : int64_t(rt.ToNum(A(0)));
    if (b < 0) b = std::max<int64_t>(0, len + b); else b = std::min<int64_t>(len, b);
    int64_t e = A(1).IsUndef() ? len : int64_t(rt.ToNum(A(1)));
    if (e < 0) e = std::max<int64_t>(0, len + e); else e = std::min<int64_t>(len, e);
    size_t count = b < e ? size_t(e - b) : 0;

    std::wstring contentType = A(2).IsUndef() ? L"" : ToLower(rt.ToStr(A(2)));

    Obj* newBlob = rt.NewObject(rt.blobProto ? rt.blobProto : rt.objectProto);
    newBlob->X();
    newBlob->x->bufferData = std::make_shared<std::vector<uint8_t>>(count);
    if (count > 0) {
        memcpy(newBlob->x->bufferData->data(), data.data() + b, count);
    }
    rt.DefineData(newBlob, L"size", Value::N(double(count)));
    rt.DefineData(newBlob, L"type", Value::S(contentType));
    rt.DefineData(newBlob, L"\x02isBlob", Value::B(true), false);
    return Value::O(newBlob);
}

// URL.createObjectURL / URL.revokeObjectURL
NATIVE(URL_createObjectURL) {
    UNUSED;
    if (args.empty() || !A(0).IsObj()) {
        rt.Throw(L"TypeError", L"Failed to execute 'createObjectURL' on 'URL': Overload resolution failed.");
    }
    Obj* target = A(0).o;
    std::wstring origin = rt.host ? ParseUrl(rt.host->PageUrl()).Origin() : L"https://www.youtube.com";
    if (origin.empty() || origin == L"about:blank") origin = L"https://www.youtube.com";
    std::wstring url = L"blob:" + origin + L"/" + std::to_wstring(rt.nextBlobId++);
    rt.objectUrls[url] = target;
    return Value::S(url);
}

NATIVE(URL_revokeObjectURL) {
    UNUSED;
    if (!args.empty() && !A(0).IsUndef()) {
        std::wstring url = rt.ToStr(A(0));
        rt.objectUrls.erase(url);
    }
    return Value();
}

void OnMediaSrcChanged(Runtime& rt, Node* n, const std::wstring& srcVal, const Value& videoElemVal) {
    (void)srcVal; (void)videoElemVal;
    if (n && (n->name == L"video" || n->name == L"audio")) MediaSrcChanged(rt, n);
}

NATIVE(Doc_write);

NATIVE(Win_writeEmbed) {
    UNUSED;
    std::wstring html;
    for (auto& a : args) html += rt.ToStr(a);
    if (!html.empty()) {
        std::vector<Value> docArgs{Value::S(html)};
        return Doc_write(rt, self, Value::O(rt.doc ? rt.WrapNode(rt.doc->root.get()) : nullptr), docArgs);
    }
    return Value();
}

NATIVE(Doc_open) {
    UNUSED;
    return Value::O(rt.doc ? rt.WrapNode(rt.doc->root.get()) : nullptr);
}

NATIVE(Doc_close) {
    UNUSED;
    Dirty(rt);
    return Value();
}

Obj* MakeRect(Runtime& rt, double x, double y, double w, double h) {
    Obj* r = rt.NewObject();
    rt.DefineData(r, L"x", Value::N(x)); rt.DefineData(r, L"y", Value::N(y));
    rt.DefineData(r, L"left", Value::N(x)); rt.DefineData(r, L"top", Value::N(y));
    rt.DefineData(r, L"width", Value::N(w)); rt.DefineData(r, L"height", Value::N(h));
    rt.DefineData(r, L"right", Value::N(x + w)); rt.DefineData(r, L"bottom", Value::N(y + h));
    return r;
}
bool RectOf(Runtime& rt, Node* n, double& x, double& y, double& w, double& h) {
    x = y = w = h = 0;
    return rt.host && rt.host->NodeRect(n, x, y, w, h);
}
NATIVE(El_getBoundingClientRect) { UNUSED; double x, y, w, h; RectOf(rt, N(rt, thisV), x, y, w, h); return Value::O(MakeRect(rt, x, y, w, h)); }
NATIVE(El_getClientRects) { UNUSED; double x, y, w, h; RectOf(rt, N(rt, thisV), x, y, w, h); return Value::O(rt.NewArrayFrom({Value::O(MakeRect(rt, x, y, w, h))})); }
NATIVE(El_offsetWidth) { UNUSED; double x, y, w, h; RectOf(rt, N(rt, thisV), x, y, w, h); return Value::N(std::round(w)); }
NATIVE(El_offsetHeight) { UNUSED; double x, y, w, h; RectOf(rt, N(rt, thisV), x, y, w, h); return Value::N(std::round(h)); }
NATIVE(El_offsetTop) { UNUSED; double x, y, w, h; RectOf(rt, N(rt, thisV), x, y, w, h); return Value::N(std::round(y)); }
NATIVE(El_offsetLeft) { UNUSED; double x, y, w, h; RectOf(rt, N(rt, thisV), x, y, w, h); return Value::N(std::round(x)); }
NATIVE(El_offsetParent) { UNUSED; return W(rt, BodyElem(rt)); }
NATIVE(El_click) {
    UNUSED;
    Node* n = N(rt, thisV);
    Obj* ev = nullptr;
    {
        std::vector<Value> a{Value::S(L"click")};
        Obj* opts = rt.NewObject();
        rt.DefineData(opts, L"bubbles", Value::B(true));
        rt.DefineData(opts, L"cancelable", Value::B(true));
        a.push_back(Value::O(opts));
        Value e = rt.Construct(Value::O(rt.ctors[L"Event"]), a);
        ev = e.o;
    }
    bool ok = rt.DispatchEvent(n, ev);
    if (ok) {
        // varsayilan eylemler: onay kutusu, gonder dugmesi
        if (n->name == L"input") {
            std::wstring t = ToLower(AttrOr(n, L"type"));
            if (t == L"checkbox") { n->checked = !(n->dirtyChecked ? n->checked : n->Attr(L"checked") != nullptr); n->dirtyChecked = true; Dirty(rt); }
            if (t == L"submit" && rt.host) for (Node* p = n->parent; p; p = p->parent) if (p->name == L"form") { rt.host->SubmitForm(p, n); break; }
        }
    }
    return Value();
}

// ---------------- style / dataset / classList (ozel nesneler) ----------------

std::wstring Kebab(const std::wstring& k) {
    std::wstring o;
    for (wchar_t c : k) {
        if (c >= L'A' && c <= L'Z') { o += L'-'; o += wchar_t(c + 32); }
        else o += c;
    }
    if (StartsWith(o, L"webkit-") || StartsWith(o, L"moz-") || StartsWith(o, L"ms-")) o = L"-" + o;
    if (o == L"css-float") o = L"float";
    return o;
}
std::wstring Camel(const std::wstring& k) {
    std::wstring o;
    bool up = false;
    for (wchar_t c : k) {
        if (c == L'-') { up = true; continue; }
        o += up ? wchar_t(towupper(c)) : c;
        up = false;
    }
    return o;
}

NATIVE(El_style) {
    UNUSED;
    Obj* s = rt.NewObject(rt.styleProto);
    s->cls = Cls::StyleDecl;
    s->X().node = N(rt, thisV);
    return Value::O(s);
}
NATIVE(El_dataset) {
    UNUSED;
    Obj* s = rt.NewObject();
    s->cls = Cls::Dataset;
    s->X().node = N(rt, thisV);
    return Value::O(s);
}
NATIVE(El_classList) {
    UNUSED;
    Obj* s = rt.NewObject(rt.classListProto);
    s->cls = Cls::ClassList;
    s->X().node = N(rt, thisV);
    return Value::O(s);
}

std::vector<Decl> InlineDecls(Node* n) {
    auto* st = n->Attr(L"style");
    return st ? ParseDeclarations(*st) : std::vector<Decl>();
}
void WriteDecls(Runtime& rt, Node* n, const std::vector<Decl>& d) {
    std::wstring o;
    for (auto& x : d) {
        if (!o.empty()) o += L" ";
        o += x.prop + L": " + x.value + (x.important ? L" !important" : L"") + L";";
    }
    if (o.empty()) RemoveAttr(rt, n, L"style"); else SetAttr(rt, n, L"style", o);
}
void StyleSet(Runtime& rt, Node* n, const std::wstring& prop, const std::wstring& value, bool important) {
    std::vector<Decl> d = InlineDecls(n);
    bool found = false;
    for (size_t i = 0; i < d.size(); i++) {
        if (d[i].prop == prop) {
            if (value.empty()) d.erase(d.begin() + long(i));
            else { d[i].value = value; d[i].important = important; }
            found = true;
            break;
        }
    }
    if (!found && !value.empty()) { Decl x; x.prop = prop; x.value = value; x.important = important; d.push_back(x); }
    WriteDecls(rt, n, d);
    Dirty(rt);
}
NATIVE(Style_setProperty) {
    UNUSED;
    if (!thisV.IsObj() || thisV.o->cls != Cls::StyleDecl) rt.Throw(L"TypeError", L"Illegal invocation");
    StyleSet(rt, thisV.o->x->node, ToLower(rt.ToStr(A(0))), A(1).IsNullish() ? L"" : rt.ToStr(A(1)), ToLower(rt.ToStr(A(2))) == L"important");
    return Value();
}
NATIVE(Style_getPropertyValue) {
    UNUSED;
    if (!thisV.IsObj() || thisV.o->cls != Cls::StyleDecl) rt.Throw(L"TypeError", L"Illegal invocation");
    std::wstring p = rt.ToStr(A(0));
    if (!StartsWith(p, L"--")) p = ToLower(p);
    if (!thisV.o->props.Find(L"\x02readonly"))
        for (auto& d : InlineDecls(thisV.o->x->node)) if (d.prop == p) return Value::S(d.value);
    // getComputedStyle nesnesi icin kayitli degerler
    Value v = rt.Get(thisV, L"\x02computed:" + p);
    return v.IsStr() ? v : Value::S(L"");
}
NATIVE(Style_removeProperty) {
    UNUSED;
    if (!thisV.IsObj() || thisV.o->cls != Cls::StyleDecl) rt.Throw(L"TypeError", L"Illegal invocation");
    StyleSet(rt, thisV.o->x->node, ToLower(rt.ToStr(A(0))), L"", false);
    return Value::S(L"");
}

Node* CLNode(Runtime& rt, const Value& thisV) {
    if (thisV.IsObj() && thisV.o->cls == Cls::ClassList && thisV.o->x) return thisV.o->x->node;
    rt.Throw(L"TypeError", L"Illegal invocation");
}
void SetClasses(Runtime& rt, Node* n, const std::vector<std::wstring>& cls) {
    std::wstring s;
    for (auto& c : cls) { if (!s.empty()) s += L' '; s += c; }
    SetAttr(rt, n, L"class", s);
    Dirty(rt);
}
NATIVE(CL_add) {
    UNUSED;
    Node* n = CLNode(rt, thisV);
    std::vector<std::wstring> c = n->classes;
    for (auto& a : args) { std::wstring t = rt.ToStr(a); if (t.empty()) continue; if (std::find(c.begin(), c.end(), t) == c.end()) c.push_back(t); }
    SetClasses(rt, n, c);
    return Value();
}
NATIVE(CL_remove) {
    UNUSED;
    Node* n = CLNode(rt, thisV);
    std::vector<std::wstring> c = n->classes;
    for (auto& a : args) { std::wstring t = rt.ToStr(a); c.erase(std::remove(c.begin(), c.end(), t), c.end()); }
    SetClasses(rt, n, c);
    return Value();
}
NATIVE(CL_contains) {
    UNUSED;
    Node* n = CLNode(rt, thisV);
    std::wstring t = rt.ToStr(A(0));
    return Value::B(std::find(n->classes.begin(), n->classes.end(), t) != n->classes.end());
}
NATIVE(CL_toggle) {
    UNUSED;
    Node* n = CLNode(rt, thisV);
    std::wstring t = rt.ToStr(A(0));
    std::vector<std::wstring> c = n->classes;
    bool has = std::find(c.begin(), c.end(), t) != c.end();
    bool want = A(1).IsUndef() ? !has : rt.Truthy(A(1));
    if (want && !has) c.push_back(t);
    if (!want && has) c.erase(std::remove(c.begin(), c.end(), t), c.end());
    SetClasses(rt, n, c);
    return Value::B(want);
}
NATIVE(CL_replace) {
    UNUSED;
    Node* n = CLNode(rt, thisV);
    std::wstring a = rt.ToStr(A(0)), b = rt.ToStr(A(1));
    std::vector<std::wstring> c = n->classes;
    bool f = false;
    for (auto& x : c) if (x == a) { x = b; f = true; }
    if (f) SetClasses(rt, n, c);
    return Value::B(f);
}
NATIVE(CL_item) { UNUSED; Node* n = CLNode(rt, thisV); double i = rt.ToNum(A(0)); return (i >= 0 && i < double(n->classes.size())) ? Value::S(n->classes[size_t(i)]) : Value::Null_(); }
NATIVE(CL_length) { UNUSED; return Value::N(double(CLNode(rt, thisV)->classes.size())); }
NATIVE(CL_value) { UNUSED; Node* n = CLNode(rt, thisV); auto* c = n->Attr(L"class"); return Value::S(c ? *c : L""); }
NATIVE(CL_iter) {
    UNUSED;
    Node* n = CLNode(rt, thisV);
    std::vector<Value> v;
    for (auto& c : n->classes) v.push_back(Value::S(c));
    return Value::O(rt.MakeIteratorFromList(v));
}
NATIVE(CL_forEach) {
    UNUSED;
    Node* n = CLNode(rt, thisV);
    std::vector<std::wstring> c = n->classes;
    for (size_t i = 0; i < c.size(); i++) { std::vector<Value> a{Value::S(c[i]), Value::N(double(i)), thisV}; rt.Call(A(0), A(1), a); }
    return Value();
}

// ---------------- Storage ----------------

std::map<std::wstring, std::wstring>& Store(Runtime& rt, Obj* o) { return o->x->num ? rt.sessionStore : rt.localStore; }
Obj* ThisStore(Runtime& rt, const Value& v) {
    if (v.IsObj() && v.o->cls == Cls::Storage) return v.o;
    rt.Throw(L"TypeError", L"Illegal invocation");
}
NATIVE(St_getItem) { UNUSED; auto& m = Store(rt, ThisStore(rt, thisV)); auto it = m.find(rt.ToStr(A(0))); return it == m.end() ? Value::Null_() : Value::S(it->second); }
NATIVE(St_setItem) {
    UNUSED;
    auto& m = Store(rt, ThisStore(rt, thisV));
    std::wstring k = rt.ToStr(A(0)), v = rt.ToStr(A(1));
    size_t total = 0;
    for (auto& e : m) total += e.first.size() + e.second.size();
    if (total + k.size() + v.size() > 5u * 1024 * 1024) rt.Throw(L"Error", L"QuotaExceededError: Storage quota exceeded");
    m[k] = v;
    return Value();
}
NATIVE(St_removeItem) { UNUSED; Store(rt, ThisStore(rt, thisV)).erase(rt.ToStr(A(0))); return Value(); }
NATIVE(St_clear) { UNUSED; Store(rt, ThisStore(rt, thisV)).clear(); return Value(); }
NATIVE(St_key) {
    UNUSED;
    auto& m = Store(rt, ThisStore(rt, thisV));
    double i = rt.ToNum(A(0));
    if (i < 0 || i >= double(m.size())) return Value::Null_();
    auto it = m.begin();
    std::advance(it, long(i));
    return Value::S(it->first);
}
NATIVE(St_length) { UNUSED; return Value::N(double(Store(rt, ThisStore(rt, thisV)).size())); }

// Ozel nesne get/set kancalari
bool ExoticGet(Runtime& rt, Obj* o, const std::wstring& key, Value& out) {
    if (!o->x) return false;
    if (o->cls == Cls::StyleDecl) {
        Node* n = o->x->node;
        if (key == L"\x02keys") {
            std::vector<Value> ks;
            if (n) for (auto& d : InlineDecls(n)) ks.push_back(Value::S(Camel(d.prop)));
            out = Value::O(rt.NewArrayFrom(ks));
            return true;
        }
        if (!n || rt.HasProperty(rt.styleProto, key) || (!key.empty() && key[0] < 32)) return false;
        bool computed = o->props.Find(L"\x02readonly") != nullptr;   // getComputedStyle sonucu: satir ici stil degil
        if (key == L"cssText") { auto* s = n->Attr(L"style"); out = Value::S(computed ? L"" : s ? *s : L""); return true; }
        if (key == L"length" && !computed) { out = Value::N(double(InlineDecls(n).size())); return true; }
        std::wstring prop = Kebab(key);
        if (!computed) for (auto& d : InlineDecls(n)) if (d.prop == prop) { out = Value::S(d.value); return true; }
        Prop* p = o->props.Find(L"\x02computed:" + prop);
        out = p ? p->v : Value::S(L"");
        return true;
    }
    if (o->cls == Cls::Dataset) {
        Node* n = o->x->node;
        if (!n) return false;
        if (key == L"\x02keys") {
            std::vector<Value> ks;
            for (auto& a : n->attrs) if (StartsWith(a.first, L"data-")) ks.push_back(Value::S(Camel(a.first.substr(5))));
            out = Value::O(rt.NewArrayFrom(ks));
            return true;
        }
        if (!key.empty() && key[0] < 32) return false;
        auto* v = n->Attr((L"data-" + Kebab(key)).c_str());
        if (!v) return false;
        out = Value::S(*v);
        return true;
    }
    if (o->cls == Cls::Storage) {
        auto& m = Store(rt, o);
        if (key == L"\x02keys") {
            std::vector<Value> ks;
            for (auto& e : m) ks.push_back(Value::S(e.first));
            out = Value::O(rt.NewArrayFrom(ks));
            return true;
        }
        if (rt.HasProperty(rt.storageProto, key)) return false;
        auto it = m.find(key);
        if (it == m.end()) return false;
        out = Value::S(it->second);
        return true;
    }
    return false;
}
bool ExoticSet(Runtime& rt, Obj* o, const std::wstring& key, const Value& v) {
    if (!o->x) return false;
    bool del = StartsWith(key, L"\x02del:");
    std::wstring k = del ? key.substr(5) : key;
    if (o->cls == Cls::StyleDecl) {
        Node* n = o->x->node;
        if (!n || StartsWith(k, L"\x02")) return false;
        if (o->props.Find(L"\x02readonly")) return true;   // hesaplanmis stil salt okunur (sessizce yok sayilir)
        if (k == L"cssText") { SetAttr(rt, n, L"style", rt.ToStr(v)); Dirty(rt); return true; }
        StyleSet(rt, n, Kebab(k), del || v.IsNullish() ? L"" : rt.ToStr(v), false);
        return true;
    }
    if (o->cls == Cls::Dataset) {
        Node* n = o->x->node;
        if (!n) return false;
        if (del) RemoveAttr(rt, n, L"data-" + Kebab(k));
        else SetAttr(rt, n, L"data-" + Kebab(k), rt.ToStr(v));
        Dirty(rt);
        return true;
    }
    if (o->cls == Cls::Storage) {
        if (rt.HasProperty(rt.storageProto, k)) return false;
        auto& m = Store(rt, o);
        if (del) {
            m.erase(k);
        } else {
            std::wstring val = rt.ToStr(v);
            size_t total = 0;
            for (auto& e : m) if (e.first != k) total += e.first.size() + e.second.size();
            if (total + k.size() + val.size() > 5u * 1024 * 1024) rt.Throw(L"Error", L"QuotaExceededError: Storage quota exceeded");
            m[k] = std::move(val);
        }
        return true;
    }
    return false;
}

// ---------------- Olaylar ----------------

NATIVE(Event_ctor) {
    UNUSED;
    if (!rt.nativeNewTarget) rt.Throw(L"TypeError", L"Failed to construct 'Event': Please use the 'new' operator");
    Obj* proto = rt.eventProto;
    Value np = rt.Get(Value::O(rt.nativeNewTarget), L"prototype");
    if (np.IsObj()) proto = np.o;
    Obj* e = rt.NewObject(proto);
    e->cls = Cls::Event;
    e->X();
    rt.DefineData(e, L"type", Value::S(rt.ToStr(A(0))));
    bool bubbles = false, cancelable = false, composed = false;
    Value detail = Value::Null_();
    if (A(1).IsObj()) {
        bubbles = rt.Truthy(rt.Get(A(1), L"bubbles"));
        cancelable = rt.Truthy(rt.Get(A(1), L"cancelable"));
        composed = rt.Truthy(rt.Get(A(1), L"composed"));
        if (rt.HasProperty(A(1).o, L"detail")) detail = rt.Get(A(1), L"detail");
        for (const wchar_t* k : {L"key", L"code", L"keyCode", L"clientX", L"clientY", L"button", L"ctrlKey", L"shiftKey", L"altKey", L"metaKey"})
            if (rt.HasProperty(A(1).o, k)) rt.DefineData(e, k, rt.Get(A(1), k));
    }
    rt.DefineData(e, L"bubbles", Value::B(bubbles));
    rt.DefineData(e, L"cancelable", Value::B(cancelable));
    rt.DefineData(e, L"composed", Value::B(composed));
    rt.DefineData(e, L"detail", detail);
    rt.DefineData(e, L"timeStamp", Value::N(rt.Now()));
    rt.DefineData(e, L"isTrusted", Value::B(false));
    rt.DefineData(e, L"target", Value::Null_());
    rt.DefineData(e, L"currentTarget", Value::Null_());
    rt.DefineData(e, L"eventPhase", Value::N(0));
    return Value::O(e);
}
Obj* ThisEvent(Runtime& rt, const Value& v) {
    if (v.IsObj() && v.o->cls == Cls::Event) return v.o;
    rt.Throw(L"TypeError", L"Illegal invocation");
}
NATIVE(Ev_preventDefault) { UNUSED; Obj* e = ThisEvent(rt, thisV); if (rt.Truthy(rt.Get(thisV, L"cancelable"))) e->x->defaultPrevented = true; return Value(); }
NATIVE(Ev_stopPropagation) { UNUSED; ThisEvent(rt, thisV)->x->stopProp = true; return Value(); }
NATIVE(Ev_defaultPrevented) { UNUSED; return Value::B(ThisEvent(rt, thisV)->x->defaultPrevented); }
NATIVE(Ev_composedPath) {
    UNUSED;
    Value p = thisV.IsObj() ? rt.Get(thisV, L"\x02path") : Value();
    if (p.IsObj() && p.o->cls == Cls::Array) return Value::O(rt.NewArrayFrom(p.o->elems));
    return Value::O(rt.NewArray(0));
}
NATIVE(Ev_initEvent) {
    UNUSED;
    Obj* e = ThisEvent(rt, thisV);
    rt.DefineData(e, L"type", Value::S(rt.ToStr(A(0))));
    rt.DefineData(e, L"bubbles", Value::B(rt.Truthy(A(1))));
    rt.DefineData(e, L"cancelable", Value::B(rt.Truthy(A(2))));
    return Value();
}

Obj* ListenerHost(Runtime& rt, const Value& thisV) {
    if (thisV.IsObj()) return thisV.o;
    if (thisV.IsUndef()) return rt.global;
    rt.Throw(L"TypeError", L"Illegal invocation");
}
NATIVE(ET_addEventListener) {
    UNUSED;
    Obj* t = ListenerHost(rt, thisV);
    if (!IsCallable(A(1)) && !A(1).IsObj()) return Value();
    Listener l;
    l.type = rt.ToStr(A(0));
    l.fn = A(1);
    if (A(2).IsObj()) { l.capture = rt.Truthy(rt.Get(A(2), L"capture")); l.once = rt.Truthy(rt.Get(A(2), L"once")); }
    else l.capture = rt.Truthy(A(2));
    auto& ls = t->X().listeners;
    for (auto& e : ls) if (e.type == l.type && rt.StrictEq(e.fn, l.fn) && e.capture == l.capture) return Value();
    if (ls.size() < 10000) ls.push_back(l);
    return Value();
}
NATIVE(ET_removeEventListener) {
    UNUSED;
    Obj* t = ListenerHost(rt, thisV);
    if (!t->x) return Value();
    auto& ls = t->x->listeners;
    std::wstring type = rt.ToStr(A(0));
    for (size_t i = 0; i < ls.size(); i++) if (ls[i].type == type && rt.StrictEq(ls[i].fn, A(1))) { ls.erase(ls.begin() + long(i)); break; }
    return Value();
}
NATIVE(ET_dispatchEvent) {
    UNUSED;
    if (!A(0).IsObj() || A(0).o->cls != Cls::Event) rt.Throw(L"TypeError", L"Failed to execute 'dispatchEvent': parameter 1 is not of type 'Event'.");
    Node* n = NOpt(thisV);
    if (n) return Value::B(rt.DispatchEvent(n, A(0).o));
    // window ya da duz nesne
    Obj* t = ListenerHost(rt, thisV);
    Value ev = A(0);
    rt.Put(ev, L"target", Value::O(t));
    rt.Put(ev, L"currentTarget", Value::O(t));
    std::wstring type = rt.ToStr(rt.Get(ev, L"type"));
    // on<olay> ozelligi (window disindaki duz EventTarget'lar: AbortSignal vb.)
    if (t != rt.global) {
        Value h = rt.Get(Value::O(t), L"on" + type);
        if (IsCallable(h)) {
            std::vector<Value> a{ev};
            try { rt.Call(h, Value::O(t), a); } catch (JSThrow& e) { rt.Report(L"olay: " + type, e); }
        }
    }
    if (t->x) {
        auto ls = t->x->listeners;
        for (auto& l : ls) {
            if (l.type != type) continue;
            if (l.once) {
                auto& real = t->x->listeners;
                for (size_t i = 0; i < real.size(); i++) if (real[i].type == l.type && rt.StrictEq(real[i].fn, l.fn)) { real.erase(real.begin() + long(i)); break; }
            }
            std::vector<Value> a{ev};
            try {
                if (IsCallable(l.fn)) rt.Call(l.fn, Value::O(t), a);
                else if (l.fn.IsObj()) rt.Call(rt.Get(l.fn, L"handleEvent"), l.fn, a);
            } catch (JSThrow& e) {
                rt.Report(L"olay: " + type, e);   // dinleyici hatasi digerlerini durdurmaz
            }
            if (A(0).o->x->stopProp && false) break;
        }
    }
    return Value::B(!A(0).o->x->defaultPrevented);
}

void DispatchSimpleToObj(Runtime& rt, Obj* target, const std::wstring& type) {
    if (!target) return;
    std::vector<Value> a{Value::S(type)};
    Value ev = rt.Construct(Value::O(rt.ctors[L"Event"]), a);
    if (!ev.IsObj()) return;
    rt.Put(ev, L"target", Value::O(target));
    rt.Put(ev, L"currentTarget", Value::O(target));

    // 1) inline handler: target["on" + type]
    std::wstring onName = L"on" + type;
    Value h = rt.Get(Value::O(target), onName);
    if (IsCallable(h)) {
        std::vector<Value> args{ev};
        rt.Call(h, Value::O(target), args);
    }

    // 2) EventTarget listeners: target->x->listeners
    if (target->x) {
        auto ls = target->x->listeners;
        for (auto& l : ls) {
            if (l.type != type) continue;
            std::vector<Value> args{ev};
            if (IsCallable(l.fn)) rt.Call(l.fn, Value::O(target), args);
            else if (l.fn.IsObj()) rt.Call(rt.Get(l.fn, L"handleEvent"), l.fn, args);
        }
    }
}

// ---------------- Document ----------------

NATIVE(Doc_documentElement) { UNUSED; return W(rt, HtmlElem(rt, NOpt(thisV))); }
NATIVE(Doc_body) { UNUSED; return W(rt, BodyElem(rt, NOpt(thisV))); }
NATIVE(Doc_head) { UNUSED; return W(rt, HeadElem(rt, NOpt(thisV))); }
NATIVE(Doc_createHTMLDocument) {
    UNUSED;
    Document& d = Doc(rt);
    Node* nd = NewNode(d, Node::Doc, L"");
    nd->kind = Node::Doc;
    nd->name.clear();
    auto frag = ParseFragment(L"<html><head><title>" + HtmlEscape(A(0).IsUndef() ? L"" : rt.ToStr(A(0))) + L"</title></head><body></body></html>", d);
    for (auto& f : frag) { f->parent = nd; nd->kids.push_back(std::move(f)); }
    return W(rt, nd);
}
NATIVE(Doc_title) { UNUSED; return Value::S(Doc(rt).title); }
NATIVE(Doc_setTitle) { UNUSED; Doc(rt).title = rt.ToStr(A(0)); Dirty(rt); return Value(); }
Url PageUrlParts(Runtime& rt);

static bool IsSecureCookieContext(Runtime& rt) {
    Url u = PageUrlParts(rt);
    return u.IsSecure() || u.scheme == L"about" || u.host == L"localhost" || u.host == L"127.0.0.1" || u.host == L"[::1]";
}

NATIVE(Doc_cookie) {
    UNUSED;
    double now = rt.Now();
    bool secureCtx = IsSecureCookieContext(rt);
    std::wstring result;
    for (auto it = rt.cookies.begin(); it != rt.cookies.end(); ) {
        if (it->second.expires >= 0 && it->second.expires <= now) {
            it = rt.cookies.erase(it);
        } else {
            if (!it->second.httpOnly && (!it->second.secure || secureCtx)) {
                if (!result.empty()) result += L"; ";
                result += it->first + L"=" + it->second.value;
            }
            ++it;
        }
    }
    return Value::S(result);
}

static void SetCookieInternal(Runtime& rt, const std::wstring& rawStr, bool fromHttp) {
    std::wstring s = rawStr;
    while (!s.empty() && iswspace(s.front())) s.erase(s.begin());
    while (!s.empty() && iswspace(s.back())) s.pop_back();
    if (s.empty() || s.size() > 4096) return;
    for (wchar_t c : s) {
        if ((c < 0x20 && c != L'\t') || c == 0x7F) return; // CRLF / kontrol karakteri engeli
    }

    std::vector<std::wstring> parts;
    size_t start = 0;
    while (start < s.size()) {
        size_t semi = s.find(L';', start);
        if (semi == std::wstring::npos) {
            parts.push_back(s.substr(start));
            break;
        }
        parts.push_back(s.substr(start, semi - start));
        start = semi + 1;
    }
    if (parts.empty()) return;

    std::wstring pair = parts[0];
    while (!pair.empty() && iswspace(pair.front())) pair.erase(pair.begin());
    while (!pair.empty() && iswspace(pair.back())) pair.pop_back();

    size_t eq = pair.find(L'=');
    if (eq == std::wstring::npos) return;
    std::wstring name = pair.substr(0, eq);
    std::wstring val = pair.substr(eq + 1);
    while (!name.empty() && iswspace(name.front())) name.erase(name.begin());
    while (!name.empty() && iswspace(name.back())) name.pop_back();
    while (!val.empty() && iswspace(val.front())) val.erase(val.begin());
    while (!val.empty() && iswspace(val.back())) val.pop_back();

    if (name.empty()) return;

    Cookie ck;
    ck.value = val;
    ck.expires = -1; // varsayilan: oturum cerezi

    double now = rt.Now();

    for (size_t i = 1; i < parts.size(); i++) {
        std::wstring p = parts[i];
        while (!p.empty() && iswspace(p.front())) p.erase(p.begin());
        while (!p.empty() && iswspace(p.back())) p.pop_back();
        if (p.empty()) continue;

        size_t pEq = p.find(L'=');
        std::wstring attrName = (pEq == std::wstring::npos) ? p : p.substr(0, pEq);
        std::wstring attrVal = (pEq == std::wstring::npos) ? L"" : p.substr(pEq + 1);
        while (!attrName.empty() && iswspace(attrName.front())) attrName.erase(attrName.begin());
        while (!attrName.empty() && iswspace(attrName.back())) attrName.pop_back();
        while (!attrVal.empty() && iswspace(attrVal.front())) attrVal.erase(attrVal.begin());
        while (!attrVal.empty() && iswspace(attrVal.back())) attrVal.pop_back();

        std::wstring lowerAttr = ToLower(attrName);
        if (lowerAttr == L"max-age") {
            int sec = _wtoi(attrVal.c_str());
            if (sec <= 0) ck.expires = 0;
            else ck.expires = now + double(sec) * 1000.0;
        } else if (lowerAttr == L"expires") {
            double parsed = ParseDate(attrVal);
            if (!std::isnan(parsed)) ck.expires = parsed;
        } else if (lowerAttr == L"path") {
            ck.path = attrVal;
        } else if (lowerAttr == L"domain") {
            ck.domain = attrVal;
        } else if (lowerAttr == L"secure") {
            ck.secure = true;
        } else if (lowerAttr == L"httponly") {
            ck.httpOnly = true;
        }
    }

    bool secureCtx = IsSecureCookieContext(rt);
    if (!fromHttp && ck.httpOnly) return; // JS HttpOnly cerez olusturamaz
    if (!secureCtx && ck.secure) return;  // Guvensiz baglam Secure cerez olusturamaz
    auto existing = rt.cookies.find(name);
    if (existing != rt.cookies.end()) {
        if (!fromHttp && existing->second.httpOnly) return; // JS HttpOnly cerezi ezemez/silemez
        if (!secureCtx && existing->second.secure) return;  // Guvensiz baglam Secure cerezi ezemez
    }

    if (ck.expires >= 0 && ck.expires <= now) {
        rt.cookies.erase(name);
    } else if (existing != rt.cookies.end() || rt.cookies.size() < 256) {
        rt.cookies[name] = std::move(ck);
    }
}

NATIVE(Doc_setCookie) {
    UNUSED;
    SetCookieInternal(rt, rt.ToStr(A(0)), false);
    return Value();
}
NATIVE(Doc_readyState) { UNUSED; return Value::S(rt.inTask && rt.currentScript ? L"loading" : L"complete"); }
NATIVE(Doc_URL) { UNUSED; return Value::S(rt.host ? rt.host->PageUrl() : L"about:blank"); }
NATIVE(Doc_referrer) { UNUSED; return Value::S(L""); }
NATIVE(Doc_domain) { UNUSED; Url u = ParseUrl(rt.host ? rt.host->PageUrl() : L""); return Value::S(u.host); }
NATIVE(Doc_currentScript) { UNUSED; return W(rt, rt.currentScript); }
NATIVE(Doc_activeElement) { UNUSED; return W(rt, BodyElem(rt)); }
NATIVE(Doc_false) { UNUSED; return Value::B(false); }
NATIVE(Doc_true) { UNUSED; return Value::B(true); }
NATIVE(Doc_visible) { UNUSED; return Value::S(L"visible"); }
NATIVE(Doc_charset) { UNUSED; return Value::S(L"UTF-8"); }
NATIVE(Doc_compat) { UNUSED; return Value::S(L"CSS1Compat"); }
NATIVE(Doc_createElement) {
    UNUSED;
    std::wstring t = ToLower(rt.ToStr(A(0)));
    if (t.empty() || t.find_first_of(L" <>\"'/=") != std::wstring::npos) rt.Throw(L"Error", L"InvalidCharacterError: The tag name provided is not a valid name.");
    Node* e = NewNode(Doc(rt), Node::Elem, t);
    bool inert = rt.templateDoc && NOpt(thisV) == rt.templateDoc;
    if (t.find(L'-') != std::wstring::npos && !inert) {
        int di = CEDefFor(rt, t);
        if (di >= 0) CEUpgrade(rt, e, di);
    }
    return W(rt, e);
}
NATIVE(Doc_createElementNS) { UNUSED; std::vector<Value> a{A(1)}; return Doc_createElement(rt, self, thisV, a); }
NATIVE(Doc_createTextNode) { UNUSED; return W(rt, NewNode(Doc(rt), Node::Text, rt.ToStr(A(0)))); }
NATIVE(Doc_createComment) { UNUSED; return W(rt, NewNode(Doc(rt), Node::Comment, A(0).IsUndef() ? L"" : rt.ToStr(A(0)))); }
NATIVE(Doc_importNode) {
    UNUSED;
    Node* n = NOpt(A(0));
    if (!n) rt.Throw(L"TypeError", L"importNode: parameter 1 is not of type 'Node'");
    Node* c = Clone(rt, n, rt.Truthy(A(1)));
    // ana belgeye alinan kopyadaki tanimli ozel ogeler yukseltilir
    if (!(rt.templateDoc && NOpt(thisV) == rt.templateDoc)) CEInserted(rt, c, true);
    return W(rt, c);
}
NATIVE(Doc_adoptNode) { UNUSED; Node* n = NOpt(A(0)); if (n && n->parent) RemoveNodeCE(rt, Doc(rt), n); return A(0); }

// ---- TreeWalker / NodeIterator (onceden sirali gezinme) ----
uint32_t NodeShowBit(const Node* n) {
    switch (n->kind) {
    case Node::Elem: return n->name == L"#fragment" ? 1u << 10 : 1u;
    case Node::Text: return 1u << 2;
    case Node::Comment: return 1u << 7;
    case Node::Doc: return 1u << 8;
    case Node::Shadow: return 1u << 10;
    }
    return 0;
}
// 1 kabul, 2 reddet, 3 atla
int WalkerAccept(Runtime& rt, const Value& self, Node* n) {
    uint32_t show = uint32_t(rt.ToNum(rt.Get(self, L"whatToShow")));
    if (!(show & NodeShowBit(n))) return 3;
    Value f = rt.Get(self, L"filter");
    if (f.IsNullish()) return 1;
    std::vector<Value> a{W(rt, n)};
    Value r = IsCallable(f) ? rt.Call(f, Value(), a) : rt.Call(rt.Get(f, L"acceptNode"), f, a);
    int v = int(rt.ToNum(r));
    return v == 2 || v == 3 ? v : 1;
}
Node* PreorderNext(Node* cur, Node* root, bool skipKids) {
    if (!skipKids && !cur->kids.empty()) return cur->kids.front().get();
    for (Node* c = cur; c && c != root; c = c->parent) {
        if (Node* s = Sibling(c, 1, false)) return s;
    }
    return nullptr;
}
NATIVE(TW_nextNode) {
    UNUSED;
    Node* root = NOpt(rt.Get(thisV, L"root"));
    Node* cur = NOpt(rt.Get(thisV, L"\x02iter").IsUndef() ? rt.Get(thisV, L"currentNode") : rt.Get(thisV, L"\x02ref"));
    if (!root || !cur) return Value::Null_();
    bool iter = !rt.Get(thisV, L"\x02iter").IsUndef();
    bool fresh = iter && rt.Truthy(rt.Get(thisV, L"\x02fresh"));
    Node* n = cur;
    bool skip = false;
    for (int g = 0; g < 10000000; g++) {
        if (fresh) { fresh = false; rt.Put(thisV, L"\x02fresh", Value::B(false)); }
        else {
            n = PreorderNext(n, root, skip);
            if (!n) return Value::Null_();
        }
        int a = WalkerAccept(rt, thisV, n);
        skip = (a == 2 && !iter);
        if (a == 1) {
            rt.Put(thisV, iter ? L"\x02ref" : L"currentNode", W(rt, n));
            if (iter) rt.Put(thisV, L"referenceNode", W(rt, n));
            return W(rt, n);
        }
    }
    return Value::Null_();
}
NATIVE(TW_parentNode) {
    UNUSED;
    Node* root = NOpt(rt.Get(thisV, L"root"));
    Node* n = NOpt(rt.Get(thisV, L"currentNode"));
    while (n && n != root && (n = n->parent)) {
        if (WalkerAccept(rt, thisV, n) == 1) { rt.Put(thisV, L"currentNode", W(rt, n)); return W(rt, n); }
    }
    return Value::Null_();
}
NATIVE(TW_firstChild) {
    UNUSED;
    Node* n = NOpt(rt.Get(thisV, L"currentNode"));
    if (!n) return Value::Null_();
    for (auto& k : n->kids) if (WalkerAccept(rt, thisV, k.get()) == 1) { rt.Put(thisV, L"currentNode", W(rt, k.get())); return W(rt, k.get()); }
    return Value::Null_();
}
NATIVE(TW_nextSibling) {
    UNUSED;
    Node* n = NOpt(rt.Get(thisV, L"currentNode"));
    for (Node* s = n ? Sibling(n, 1, false) : nullptr; s; s = Sibling(s, 1, false))
        if (WalkerAccept(rt, thisV, s) == 1) { rt.Put(thisV, L"currentNode", W(rt, s)); return W(rt, s); }
    return Value::Null_();
}
Value MakeWalker(Runtime& rt, std::vector<Value>& args, bool iterator) {
    Node* root = NOpt(A(0));
    if (!root) rt.Throw(L"TypeError", L"parameter 1 is not of type 'Node'");
    Obj* w = rt.NewObject();
    rt.DefineData(w, L"root", A(0));
    rt.DefineData(w, L"whatToShow", Value::N(A(1).IsUndef() ? 4294967295.0 : double(uint32_t(rt.ToNum(A(1))))));
    rt.DefineData(w, L"filter", A(2).IsUndef() ? Value::Null_() : A(2));
    rt.DefineData(w, L"currentNode", A(0));
    rt.DefineMethod(w, L"nextNode", TW_nextNode, 0);
    if (iterator) {
        rt.DefineData(w, L"\x02iter", Value::B(true), false);
        rt.DefineData(w, L"\x02ref", A(0), false);
        rt.DefineData(w, L"\x02fresh", Value::B(true), false);
        rt.DefineData(w, L"referenceNode", A(0));
        rt.DefineMethod(w, L"detach", [](Runtime&, Obj*, const Value&, std::vector<Value>&) { return Value(); }, 0);
    } else {
        rt.DefineMethod(w, L"parentNode", TW_parentNode, 0);
        rt.DefineMethod(w, L"firstChild", TW_firstChild, 0);
        rt.DefineMethod(w, L"nextSibling", TW_nextSibling, 0);
    }
    return Value::O(w);
}
NATIVE(Doc_createTreeWalker) { UNUSED; return MakeWalker(rt, args, false); }
NATIVE(Doc_createNodeIterator) { UNUSED; return MakeWalker(rt, args, true); }
NATIVE(Doc_createDocumentFragment) { UNUSED; return W(rt, NewNode(Doc(rt), Node::Elem, L"#fragment")); }
NATIVE(Doc_createEvent) {
    UNUSED;
    std::vector<Value> a{Value::S(L"")};
    return rt.Construct(Value::O(rt.ctors[L"Event"]), a);
}
NATIVE(Doc_getElementById) {
    UNUSED;
    std::wstring id = rt.ToStr(A(0));
    Node* found = nullptr;
    ForEachElem(Doc(rt).root.get(), false, [&](Node* e) { if (e->idAttr == id) { found = e; return false; } return true; });
    return W(rt, found);
}
NATIVE(Doc_getElementsByName) {
    UNUSED;
    std::wstring nm = rt.ToStr(A(0));
    std::vector<Value> v;
    ForEachElem(Doc(rt).root.get(), false, [&](Node* e) { auto* a = e->Attr(L"name"); if (a && *a == nm) v.push_back(W(rt, e)); return true; });
    return Value::O(rt.NewArrayFrom(v));
}
Value Collect(Runtime& rt, const wchar_t* tag, const wchar_t* needAttr) {
    std::vector<Value> v;
    ForEachElem(Doc(rt).root.get(), false, [&](Node* e) { if (e->name == tag && (!needAttr || e->Attr(needAttr))) v.push_back(W(rt, e)); return true; });
    return Value::O(rt.NewArrayFrom(v));
}
NATIVE(Doc_scripts) { UNUSED; return Collect(rt, L"script", nullptr); }
NATIVE(Doc_images) { UNUSED; return Collect(rt, L"img", nullptr); }
NATIVE(Doc_links) { UNUSED; return Collect(rt, L"a", L"href"); }
NATIVE(Doc_forms) { UNUSED; return Collect(rt, L"form", nullptr); }
NATIVE(Doc_write) {
    UNUSED;
    std::wstring html;
    for (auto& a : args) html += rt.ToStr(a);
    Document& d = Doc(rt);
    auto frag = ParseFragment(html, d);
    Node* anchor = rt.currentScript;
    Node* parent = anchor && anchor->parent ? anchor->parent : BodyElem(rt);
    if (!parent) parent = d.root.get();
    Node* ref = anchor && anchor->parent ? Sibling(anchor, 1, false) : nullptr;
    std::vector<Node*> raw;
    for (auto& f : frag) { raw.push_back(f.get()); d.detached.push_back(std::move(f)); }
    for (Node* r : raw) { InsertBefore(d, parent, r, ref); }
    Dirty(rt);
    for (Node* r : raw) RunInsertedScripts(rt, r);
    return Value();
}
NATIVE(Doc_writeln) { UNUSED; args.push_back(Value::S(L"\n")); return Doc_write(rt, self, thisV, args); }
NATIVE(Doc_location) { UNUSED; return rt.Get(Value::O(rt.global), L"location"); }
NATIVE(Doc_setLocation) { UNUSED; if (rt.host) rt.pendingNav = rt.host->Resolve(rt.ToStr(A(0))); return Value(); }
NATIVE(Doc_defaultView) { UNUSED; return Value::O(rt.global); }
NATIVE(Doc_implementation) {
    UNUSED;
    Obj* o = rt.NewObject();
    rt.DefineMethod(o, L"hasFeature", Doc_true, 0);
    rt.DefineMethod(o, L"createHTMLDocument", Doc_createHTMLDocument, 1);
    return Value::O(o);
}

// ---------------- Window ----------------

NATIVE(Win_innerWidth) { UNUSED; double w = 1280, h = 800; if (rt.host) rt.host->ViewportSize(w, h); return Value::N(std::round(w)); }
NATIVE(Win_innerHeight) { UNUSED; double w = 1280, h = 800; if (rt.host) rt.host->ViewportSize(w, h); return Value::N(std::round(h)); }
NATIVE(Win_zero) { UNUSED; return Value::N(0); }
NATIVE(Win_noop) { UNUSED; return Value(); }
NATIVE(Win_null) { UNUSED; return Value::Null_(); }
NATIVE(Win_alert) {
    UNUSED;
    std::wstring m = L"[alert] " + (args.empty() ? std::wstring() : rt.ToStr(A(0)));
    if (rt.consoleLines.size() < 5000) rt.consoleLines.push_back(m);
    if (rt.host) rt.host->Log(1, m);
    return Value();
}
NATIVE(Win_confirm) { UNUSED; Win_alert(rt, self, thisV, args); return Value::B(false); }
NATIVE(Win_prompt) { UNUSED; Win_alert(rt, self, thisV, args); return Value::Null_(); }
NATIVE(Win_open) {
    UNUSED;
    if (rt.host) rt.host->Log(1, L"Açılır pencere engellendi: " + (args.empty() ? std::wstring() : rt.ToStr(A(0))));
    return Value::Null_();
}
NATIVE(Win_rAF) {
    UNUSED;
    if (!IsCallable(A(0))) return Value::N(0);
    Timer t;
    t.id = rt.nextTimerId++;
    t.due = rt.Now() + 16;
    t.interval = -1;
    t.fn = A(0);
    t.args = {Value::N(rt.Now())};
    if (rt.timers.size() < 10000) rt.timers.push_back(t);
    return Value::N(t.id);
}
NATIVE(Win_idle) {
    UNUSED;
    if (!IsCallable(A(0))) return Value::N(0);
    Obj* dl = rt.NewObject();
    rt.DefineData(dl, L"didTimeout", Value::B(false));
    rt.DefineMethod(dl, L"timeRemaining", [](Runtime&, Obj*, const Value&, std::vector<Value>&) { return Value::N(30); }, 0);
    Timer t;
    t.id = rt.nextTimerId++;
    t.due = rt.Now() + 1;
    t.interval = -1;
    t.fn = A(0);
    t.args = {Value::O(dl)};
    if (rt.timers.size() < 10000) rt.timers.push_back(t);
    return Value::N(t.id);
}
// ---- getComputedStyle: Style -> CSS degerleri ----
static std::wstring CssNum(double v) {
    if (std::fabs(v - std::round(v)) < 0.005) return std::to_wstring((long long)std::llround(v));
    wchar_t b[32]; swprintf(b, 32, L"%.2f", v);
    std::wstring r = b;
    while (!r.empty() && r.back() == L'0') r.pop_back();
    if (!r.empty() && r.back() == L'.') r.pop_back();
    return r;
}
static std::wstring CssPx(double v) { return CssNum(v) + L"px"; }
static std::wstring CssColorStr(uint32_t c) {
    unsigned a = c >> 24, r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
    if (a == 255) return L"rgb(" + std::to_wstring(r) + L", " + std::to_wstring(g) + L", " + std::to_wstring(b) + L")";
    return L"rgba(" + std::to_wstring(r) + L", " + std::to_wstring(g) + L", " + std::to_wstring(b) + L", " + CssNum(a / 255.0) + L")";
}
static std::wstring CssLen(const Len& l, double base, const wchar_t* autoTxt = L"auto") {
    if (l.u == Len::Auto) return autoTxt;
    if (l.u == Len::None) return L"none";
    if (l.u == Len::Px) return CssPx(l.v);
    if (l.u == Len::Pct) return base > 0 ? CssPx(l.v * base / 100.0) : CssNum(l.v) + L"%";
    return CssPx(ResolveLen(l, float(base)));
}
static void FillComputed(Runtime& rt, Obj* o, Node* n, const Style& s) {
    auto D = [&](const wchar_t* k, const std::wstring& v) { rt.DefineData(o, std::wstring(L"\x02computed:") + k, Value::S(v), false); };
    double rx = 0, ry = 0, rw = 0, rh = 0, pw = 0, px_ = 0, py = 0, ph = 0;
    // yerlesimi zorlamadan (getComputedStyle dongulerde cagrilir; tam yerlesim donmaya yol acar)
    if (rt.host) {
        rt.host->NodeRectNoLayout(n, rx, ry, rw, rh);
        if (n->parent && n->parent->kind == Node::Elem) rt.host->NodeRectNoLayout(n->parent, px_, py, pw, ph);
    }
    if (pw <= 0 && rt.host) { double vw = 1280, vh = 800; rt.host->ViewportSize(vw, vh); pw = vw; }
    // display
    std::wstring disp;
    bool inl = s.display == Style::Inline && s.inlineBlock;
    if (s.display == Style::None) disp = L"none";
    else if (s.display == Style::Contents) disp = L"contents";
    else if (s.flex) disp = inl ? L"inline-flex" : L"flex";
    else if (s.gridCols > 0) disp = inl ? L"inline-grid" : L"grid";
    else if (s.display == Style::Table) disp = inl ? L"inline-table" : L"table";
    else if (s.display == Style::Row) disp = L"table-row";
    else if (s.display == Style::Cell) disp = L"table-cell";
    else if (s.display == Style::ListItem) disp = L"list-item";
    else if (s.display == Style::Block) disp = s.webkitBox ? L"-webkit-box" : (s.bfc && !s.overflowHidden ? L"flow-root" : L"block");
    else disp = inl ? L"inline-block" : L"inline";
    D(L"display", disp);
    D(L"visibility", s.hidden ? L"hidden" : L"visible");
    static const wchar_t* pos[] = {L"static", L"relative", L"absolute", L"fixed", L"sticky"};
    D(L"position", pos[s.position < 5 ? s.position : 0]);
    D(L"opacity", CssNum(s.opacity));
    D(L"color", CssColorStr(s.color));
    D(L"background-color", CssColorStr(s.bg));
    D(L"background-image", s.grad || s.bgImage ? L"url()" : L"none");
    D(L"font-size", CssPx(s.fontSize));
    D(L"font-weight", std::to_wstring(s.weight));
    D(L"font-style", s.italic ? L"italic" : L"normal");
    D(L"font-family", s.family);
    D(L"line-height", s.lineHeightPx > 0 ? CssPx(s.lineHeightPx) : s.lineHeight < 0 ? std::wstring(L"normal") : CssPx(s.fontSize * s.lineHeight));
    D(L"letter-spacing", s.letterSpacing != 0 ? CssPx(s.letterSpacing) : std::wstring(L"normal"));
    D(L"text-align", s.align == 1 ? L"center" : s.align == 2 ? L"right" : L"start");
    D(L"text-transform", s.textTransform == 1 ? L"uppercase" : s.textTransform == 2 ? L"lowercase" : s.textTransform == 3 ? L"capitalize" : L"none");
    D(L"text-decoration-line", s.underline ? L"underline" : s.strike ? L"line-through" : L"none");
    D(L"text-decoration", s.underline ? L"underline" : s.strike ? L"line-through" : L"none");
    D(L"white-space", s.pre ? (s.nowrap ? L"pre" : L"pre-wrap") : s.nowrap ? L"nowrap" : L"normal");
    D(L"text-overflow", s.ellipsis ? L"ellipsis" : L"clip");
    D(L"box-sizing", s.borderBox ? L"border-box" : L"content-box");
    D(L"overflow", s.overflowHidden ? L"hidden" : L"visible");
    D(L"overflow-x", s.overflowHidden ? L"hidden" : L"visible");
    D(L"overflow-y", s.overflowHidden ? L"hidden" : L"visible");
    D(L"z-index", s.hasZIndex ? std::to_wstring(s.zIndex) : std::wstring(L"auto"));
    D(L"float", s.floatSide == 1 ? L"left" : s.floatSide == 2 ? L"right" : L"none");
    D(L"clear", s.clear == 1 ? L"left" : s.clear == 2 ? L"right" : s.clear == 3 ? L"both" : L"none");
    D(L"cursor", s.cursor == 1 ? L"pointer" : s.cursor == 2 ? L"text" : s.cursor == 3 ? L"not-allowed" : L"auto");
    D(L"flex-direction", std::wstring(s.flex == 2 ? L"column" : L"row") + (s.flexReverse ? L"-reverse" : L""));
    D(L"flex-wrap", s.flexWrap ? L"wrap" : L"nowrap");
    D(L"flex-grow", CssNum(s.flexGrow));
    D(L"flex-shrink", CssNum(s.flexShrink));
    D(L"flex-basis", CssLen(s.flexBasis, pw));
    static const wchar_t* jc[] = {L"normal", L"center", L"flex-end", L"space-between", L"space-around", L"space-evenly"};
    D(L"justify-content", jc[s.justify < 6 ? s.justify : 0]);
    static const wchar_t* ai[] = {L"normal", L"center", L"flex-end", L"flex-start", L"baseline"};
    D(L"align-items", ai[s.alignItems < 5 ? s.alignItems : 0]);
    D(L"row-gap", s.gapRow ? CssPx(s.gapRow) : std::wstring(L"normal"));
    D(L"column-gap", s.gapCol ? CssPx(s.gapCol) : std::wstring(L"normal"));
    D(L"gap", (s.gapRow ? CssPx(s.gapRow) : std::wstring(L"normal")) + L" " + (s.gapCol ? CssPx(s.gapCol) : std::wstring(L"normal")));
    D(L"order", std::to_wstring(s.order));
    static const wchar_t* side[] = {L"top", L"right", L"bottom", L"left"};
    double pad[4], bord[4];
    for (int k = 0; k < 4; k++) {
        pad[k] = ResolveLen(s.p[k], float(pw));
        bord[k] = s.display == Style::None ? 0 : s.bw[k];
        D((std::wstring(L"margin-") + side[k]).c_str(), s.m[k].u == Len::Auto ? CssPx(0) : CssLen(s.m[k], pw));
        D((std::wstring(L"padding-") + side[k]).c_str(), CssPx(pad[k]));
        D((std::wstring(L"border-") + side[k] + L"-width").c_str(), CssPx(bord[k]));
        D((std::wstring(L"border-") + side[k] + L"-style").c_str(), bord[k] > 0 ? L"solid" : L"none");
        D((std::wstring(L"border-") + side[k] + L"-color").c_str(), CssColorStr(s.bc[k]));
        D(side[k], s.position == 0 ? L"auto" : CssLen(s.inset[k], (k == 0 || k == 2) ? ph : pw));
    }
    D(L"margin", (s.m[0].u == Len::Auto ? CssPx(0) : CssLen(s.m[0], pw)) + L" " + (s.m[1].u == Len::Auto ? CssPx(0) : CssLen(s.m[1], pw)) + L" " + (s.m[2].u == Len::Auto ? CssPx(0) : CssLen(s.m[2], pw)) + L" " + (s.m[3].u == Len::Auto ? CssPx(0) : CssLen(s.m[3], pw)));
    D(L"padding", CssPx(pad[0]) + L" " + CssPx(pad[1]) + L" " + CssPx(pad[2]) + L" " + CssPx(pad[3]));
    D(L"border-width", CssPx(bord[0]));
    D(L"border-style", bord[0] > 0 ? L"solid" : L"none");
    D(L"border-color", CssColorStr(s.bc[0]));
    D(L"border-radius", s.radiusPct ? std::wstring(L"50%") : CssPx(s.radius));
    for (const wchar_t* k : {L"border-top-left-radius", L"border-top-right-radius", L"border-bottom-left-radius", L"border-bottom-right-radius"}) D(k, s.radiusPct ? std::wstring(L"50%") : CssPx(s.radius));
    // genislik/yukseklik: kullanilan deger (border-box ise kenarlik kutusu, degilse icerik kutusu)
    bool inlineOnly = disp == L"inline";
    if (s.display == Style::None) { D(L"width", L"auto"); D(L"height", L"auto"); }
    else if (inlineOnly) { D(L"width", L"auto"); D(L"height", L"auto"); }
    else {
        double cw = rw, ch = rh;
        if (!s.borderBox) { cw -= pad[1] + pad[3] + bord[1] + bord[3]; ch -= pad[0] + pad[2] + bord[0] + bord[2]; }
        // acik piksel deger verildiyse o (Chrome: width ozelliginin kendisi; border-box'ta kenarlik kutusu)
        if (s.width.u == Len::Px) cw = s.width.v;
        if (s.height.u == Len::Px) ch = s.height.v;
        D(L"width", CssPx(std::max(0.0, cw)));
        D(L"height", CssPx(std::max(0.0, ch)));
    }
    D(L"min-width", CssLen(s.minWidth, pw, L"auto"));
    D(L"max-width", CssLen(s.maxWidth, pw));
    D(L"min-height", CssLen(s.minHeight, ph, L"auto"));
    D(L"max-height", CssLen(s.maxHeight, ph));
    D(L"transform", (s.tx.v != 0 || s.ty.v != 0) ? L"matrix(1, 0, 0, 1, " + CssNum(ResolveLen(s.tx, float(rw))) + L", " + CssNum(ResolveLen(s.ty, float(rh))) + L")" : std::wstring(L"none"));
    D(L"list-style-type", s.listType == 1 ? L"decimal" : s.listType == 2 ? L"none" : s.listType == 3 ? L"circle" : s.listType == 4 ? L"square" : L"disc");
    D(L"vertical-align", s.vAlign == 1 ? L"middle" : s.vAlign == 2 ? L"top" : s.vAlign == 3 ? L"bottom" : L"baseline");
    D(L"aspect-ratio", s.aspect > 0 ? CssNum(s.aspect) + L" / 1" : std::wstring(L"auto"));
    // bilinmeyen/desteklenmeyen ama sik sorulan ozellikler: Chrome varsayilanlari
    D(L"transition-duration", L"0s"); D(L"transition-delay", L"0s"); D(L"transition-property", L"all");
    D(L"transition", L"all 0s ease 0s"); D(L"animation-name", L"none"); D(L"animation-duration", L"0s");
    D(L"animation-delay", L"0s"); D(L"animation-iteration-count", L"1"); D(L"animation-play-state", L"running");
    D(L"pointer-events", L"auto"); D(L"user-select", L"auto"); D(L"direction", L"ltr"); D(L"writing-mode", L"horizontal-tb");
    D(L"content", L"normal"); D(L"will-change", L"auto"); D(L"filter", L"none"); D(L"backdrop-filter", L"none");
    D(L"box-shadow", s.shadows ? L"rgba(0, 0, 0, 0.2) 0px 1px 3px 0px" : L"none");
    D(L"scroll-behavior", L"auto"); D(L"touch-action", L"auto"); D(L"resize", L"none"); D(L"isolation", L"auto");
    D(L"mix-blend-mode", L"normal"); D(L"object-fit", L"fill"); D(L"text-indent", L"0px"); D(L"word-break", L"normal");
    D(L"overflow-wrap", L"normal"); D(L"table-layout", L"auto"); D(L"border-collapse", s.collapse ? L"collapse" : L"separate");
    // ozel ozellikler (--x)
    if (s.vars) for (auto& kv : *s.vars) D(kv.first.c_str(), kv.second);
}

NATIVE(Win_getComputedStyle) {
    UNUSED;
    Node* n = NOpt(A(0));
    if (!n && !A(0).IsObj()) rt.Throw(L"TypeError", L"Failed to execute 'getComputedStyle' on 'Window': parameter 1 is not of type 'Element'.");
    Obj* s = rt.NewObject(rt.styleProto);
    s->cls = Cls::StyleDecl;
    s->X().node = n;
    rt.DefineData(s, L"\x02readonly", Value::B(true), false);
    if (n && n->kind == Node::Elem && rt.host) {
        if (const Style* st = rt.host->NodeStyle(n)) {
            FillComputed(rt, s, n, *st);
            return Value::O(s);
        }
    }
    // en sik sorulan hesaplanmis degerler icin makul varsayilanlar
    rt.DefineData(s, L"\x02computed:display", Value::S(n && (n->name == L"span" || n->name == L"a" || n->name == L"b" || n->name == L"i") ? L"inline" : L"block"), false);
    rt.DefineData(s, L"\x02computed:visibility", Value::S(L"visible"), false);
    rt.DefineData(s, L"\x02computed:position", Value::S(L"static"), false);
    rt.DefineData(s, L"\x02computed:opacity", Value::S(L"1"), false);
    rt.DefineData(s, L"\x02computed:font-size", Value::S(L"16px"), false);
    rt.DefineData(s, L"\x02computed:line-height", Value::S(L"20px"), false);
    rt.DefineData(s, L"\x02computed:color", Value::S(L"rgb(0, 0, 0)"), false);
    rt.DefineData(s, L"\x02computed:background-color", Value::S(L"rgba(0, 0, 0, 0)"), false);
    rt.DefineData(s, L"\x02computed:box-sizing", Value::S(L"content-box"), false);
    rt.DefineData(s, L"\x02computed:overflow", Value::S(L"visible"), false);
    if (n) {
        double rx = 0, ry = 0, rw = 0, rh = 0;
        RectOf(rt, n, rx, ry, rw, rh);
        rt.DefineData(s, L"\x02computed:width", Value::S(std::to_wstring(int(std::round(rw))) + L"px"), false);
        rt.DefineData(s, L"\x02computed:height", Value::S(std::to_wstring(int(std::round(rh))) + L"px"), false);
    }
    return Value::O(s);
}
NATIVE(Win_matchMedia) {
    UNUSED;
    std::wstring q = ToLower(rt.ToStr(A(0)));
    double w = 1280, h = 800;
    if (rt.host) rt.host->ViewportSize(w, h);
    bool m = true;
    auto num = [&](const wchar_t* key, double& out) {
        size_t p = q.find(key);
        if (p == std::wstring::npos) return false;
        p += wcslen(key);
        while (p < q.size() && (q[p] == L':' || q[p] == L' ')) p++;
        out = wcstod(q.c_str() + p, nullptr);
        return true;
    };
    double v;
    if (num(L"max-width", v) && w > v) m = false;
    if (num(L"min-width", v) && w < v) m = false;
    if (q.find(L"prefers-color-scheme: dark") != std::wstring::npos || q.find(L"prefers-color-scheme:dark") != std::wstring::npos) m = false;
    if (q.find(L"print") != std::wstring::npos) m = false;
    if (q.find(L"prefers-reduced-motion: reduce") != std::wstring::npos) m = false;
    Obj* r = rt.NewObject();
    rt.DefineData(r, L"matches", Value::B(m));
    rt.DefineData(r, L"media", Value::S(q));
    for (const wchar_t* k : {L"addListener", L"removeListener", L"addEventListener", L"removeEventListener"}) rt.DefineMethod(r, k, Win_noop, 1);
    return Value::O(r);
}

// location
NATIVE(Loc_href) { UNUSED; return Value::S(rt.host ? rt.host->PageUrl() : L"about:blank"); }
NATIVE(Loc_setHref) { UNUSED; if (rt.host) rt.pendingNav = rt.host->Resolve(rt.ToStr(A(0))); return Value(); }
Url PageUrlParts(Runtime& rt) { return ParseUrl(rt.host ? rt.host->PageUrl() : L"about:blank"); }
NATIVE(Loc_protocol) { UNUSED; Url u = PageUrlParts(rt); return Value::S(u.scheme + L":"); }
NATIVE(Loc_host) { UNUSED; Url u = PageUrlParts(rt); std::wstring o = u.Origin(); size_t p = o.find(L"://"); return Value::S(p == std::wstring::npos ? L"" : o.substr(p + 3)); }
NATIVE(Loc_hostname) { UNUSED; return Value::S(PageUrlParts(rt).host); }
NATIVE(Loc_port) { UNUSED; Url u = PageUrlParts(rt); bool def = (u.scheme == L"https" && u.port == 443) || (u.scheme == L"http" && u.port == 80); return Value::S(def || !u.port ? L"" : std::to_wstring(u.port)); }
NATIVE(Loc_pathname) { UNUSED; Url u = PageUrlParts(rt); size_t q = u.path.find(L'?'); return Value::S(u.path.substr(0, q)); }
NATIVE(Loc_search) { UNUSED; Url u = PageUrlParts(rt); size_t q = u.path.find(L'?'); return Value::S(q == std::wstring::npos ? L"" : u.path.substr(q)); }
NATIVE(Loc_hash) { UNUSED; Url u = PageUrlParts(rt); return Value::S(u.fragment.empty() ? L"" : L"#" + u.fragment); }
NATIVE(Loc_setHash) { UNUSED; return Value(); }
NATIVE(Loc_origin) { UNUSED; return Value::S(PageUrlParts(rt).Origin()); }
NATIVE(Loc_assign) { UNUSED; if (rt.host) rt.pendingNav = rt.host->Resolve(rt.ToStr(A(0))); return Value(); }
NATIVE(Loc_reload) { UNUSED; if (rt.host) rt.pendingNav = rt.host->PageUrl(); return Value(); }

// history
NATIVE(Hist_pushState) { UNUSED; if (rt.host && !A(2).IsNullish()) rt.host->SetUrlNoNav(rt.host->Resolve(rt.ToStr(A(2)))); return Value(); }
NATIVE(Hist_back) { UNUSED; if (rt.host) rt.host->HistoryGo(-1); return Value(); }
NATIVE(Hist_forward) { UNUSED; if (rt.host) rt.host->HistoryGo(1); return Value(); }
NATIVE(Hist_go) { UNUSED; if (rt.host) rt.host->HistoryGo(int(rt.ToNum(A(0)))); return Value(); }

// performance
NATIVE(Perf_now) { UNUSED; static thread_local double base = rt.Now(); return Value::N(rt.Now() - base); }
NATIVE(Perf_entries) { UNUSED; return Value::O(rt.NewArray(0)); }

// Gozlemciler (MutationObserver vb.)
NATIVE(Obs_ctor) {
    UNUSED;
    Obj* proto = nullptr;
    if (rt.nativeNewTarget) { Value p = rt.Get(Value::O(rt.nativeNewTarget), L"prototype"); if (p.IsObj()) proto = p.o; }
    Obj* o = rt.NewObject(proto);
    rt.DefineData(o, L"\x02cb", A(0), false);
    return Value::O(o);
}
NATIVE(IO_observe) {
    UNUSED;
    // IntersectionObserver: ogeyi hemen "gorunur" kabul et (tembel yuklenen resimler yuklensin)
    Value cb = rt.Get(thisV, L"\x02cb");
    if (!IsCallable(cb) || !NOpt(A(0))) return Value();
    Obj* entry = rt.NewObject();
    rt.DefineData(entry, L"isIntersecting", Value::B(true));
    rt.DefineData(entry, L"intersectionRatio", Value::N(1));
    rt.DefineData(entry, L"target", A(0));
    double x, y, w, h;
    RectOf(rt, NOpt(A(0)), x, y, w, h);
    rt.DefineData(entry, L"boundingClientRect", Value::O(MakeRect(rt, x, y, w, h)));
    rt.DefineData(entry, L"intersectionRect", Value::O(MakeRect(rt, x, y, w, h)));
    double vw = 1280, vh = 800;
    if (rt.host) rt.host->ViewportSize(vw, vh);
    rt.DefineData(entry, L"rootBounds", Value::O(MakeRect(rt, 0, 0, vw, vh)));
    rt.DefineData(entry, L"time", Value::N(rt.Now()));
    Timer t;
    t.id = rt.nextTimerId++;
    t.due = rt.Now() + 1;
    t.interval = -1;
    t.fn = cb;
    t.args = {Value::O(rt.NewArrayFrom({Value::O(entry)})), thisV};
    if (rt.timers.size() < 10000) rt.timers.push_back(t);
    return Value();
}
// ResizeObserver: tarayicilar observe() sonrasi ilk boyutu bir kez bildirir; ayni seyi yapariz
NATIVE(RO_observe) {
    UNUSED;
    Value cb = rt.Get(thisV, L"\x02cb");
    if (!IsCallable(cb) || !NOpt(A(0))) return Value();
    double x, y, w, h;
    RectOf(rt, NOpt(A(0)), x, y, w, h);
    Obj* entry = rt.NewObject();
    rt.DefineData(entry, L"target", A(0));
    rt.DefineData(entry, L"contentRect", Value::O(MakeRect(rt, 0, 0, w, h)));
    for (const wchar_t* k : {L"contentBoxSize", L"borderBoxSize", L"devicePixelContentBoxSize"}) {
        Obj* sz = rt.NewObject();
        rt.DefineData(sz, L"inlineSize", Value::N(w));
        rt.DefineData(sz, L"blockSize", Value::N(h));
        rt.DefineData(entry, k, Value::O(rt.NewArrayFrom({Value::O(sz)})));
    }
    Timer t;
    t.id = rt.nextTimerId++;
    t.due = rt.Now() + 1;
    t.interval = -1;
    t.fn = cb;
    t.args = {Value::O(rt.NewArrayFrom({Value::O(entry)})), thisV};
    if (rt.timers.size() < 10000) rt.timers.push_back(t);
    return Value();
}
NATIVE(Obs_takeRecords) { UNUSED; return Value::O(rt.NewArray(0)); }

// URL ve URLSearchParams
void ParseQuery(Runtime& rt, Obj* sp, const std::wstring& q0) {
    std::wstring q = q0;
    if (!q.empty() && q[0] == L'?') q.erase(0, 1);
    size_t st = 0;
    while (st <= q.size() && !q.empty()) {
        size_t e = q.find(L'&', st);
        if (e == std::wstring::npos) e = q.size();
        std::wstring part = q.substr(st, e - st);
        if (!part.empty()) {
            size_t eq = part.find(L'=');
            std::wstring k = part.substr(0, eq), v = eq == std::wstring::npos ? L"" : part.substr(eq + 1);
            for (auto& c : k) if (c == L'+') c = L' ';
            for (auto& c : v) if (c == L'+') c = L' ';
            std::vector<Value> a1{Value::S(k)}, a2{Value::S(v)};
            Value dk = rt.Call(rt.Get(Value::O(rt.global), L"decodeURIComponent"), Value(), a1);
            Value dv = rt.Call(rt.Get(Value::O(rt.global), L"decodeURIComponent"), Value(), a2);
            sp->elems.push_back(Value::O(rt.NewArrayFrom({dk, dv})));
        }
        st = e + 1;
        if (e >= q.size()) break;
    }
}
NATIVE(USP_ctor) {
    UNUSED;
    Obj* proto = nullptr;
    if (rt.nativeNewTarget) { Value p = rt.Get(Value::O(rt.nativeNewTarget), L"prototype"); if (p.IsObj()) proto = p.o; }
    Obj* sp = rt.NewObject(proto);
    if (A(0).IsStr()) ParseQuery(rt, sp, *A(0).s);
    else if (A(0).IsObj()) {
        if (A(0).o->cls == Cls::Array) {
            for (auto& e : A(0).o->elems) sp->elems.push_back(Value::O(rt.NewArrayFrom({Value::S(rt.ToStr(rt.GetV(e, Value::N(0)))), Value::S(rt.ToStr(rt.GetV(e, Value::N(1))))})));
        } else {
            for (auto& k : rt.OwnKeys(A(0).o, true)) sp->elems.push_back(Value::O(rt.NewArrayFrom({Value::S(k), Value::S(rt.ToStr(rt.Get(A(0), k)))})));
        }
    }
    return Value::O(sp);
}
Obj* ThisUSP(Runtime& rt, const Value& v) { if (v.IsObj()) return v.o; rt.Throw(L"TypeError", L"Illegal invocation"); }
NATIVE(USP_get) {
    UNUSED;
    std::wstring k = rt.ToStr(A(0));
    for (auto& e : ThisUSP(rt, thisV)->elems) if (e.IsObj() && e.o->elems.size() == 2 && rt.ToStr(e.o->elems[0]) == k) return e.o->elems[1];
    return Value::Null_();
}
NATIVE(USP_getAll) {
    UNUSED;
    std::wstring k = rt.ToStr(A(0));
    std::vector<Value> v;
    for (auto& e : ThisUSP(rt, thisV)->elems) if (e.IsObj() && rt.ToStr(e.o->elems[0]) == k) v.push_back(e.o->elems[1]);
    return Value::O(rt.NewArrayFrom(v));
}
NATIVE(USP_has) { UNUSED; return Value::B(!USP_get(rt, self, thisV, args).IsNullish()); }
NATIVE(USP_append) { UNUSED; ThisUSP(rt, thisV)->elems.push_back(Value::O(rt.NewArrayFrom({Value::S(rt.ToStr(A(0))), Value::S(rt.ToStr(A(1)))}))); return Value(); }
NATIVE(USP_delete) {
    UNUSED;
    Obj* sp = ThisUSP(rt, thisV);
    std::wstring k = rt.ToStr(A(0));
    std::vector<Value> keep;
    for (auto& e : sp->elems) if (!(e.IsObj() && rt.ToStr(e.o->elems[0]) == k)) keep.push_back(e);
    sp->elems = keep;
    return Value();
}
NATIVE(USP_set) { UNUSED; USP_delete(rt, self, thisV, args); return USP_append(rt, self, thisV, args); }
NATIVE(USP_toString) {
    UNUSED;
    std::wstring o;
    Value enc = rt.Get(Value::O(rt.global), L"encodeURIComponent");
    for (auto& e : ThisUSP(rt, thisV)->elems) {
        if (!e.IsObj()) continue;
        if (!o.empty()) o += L'&';
        std::vector<Value> a1{e.o->elems[0]}, a2{e.o->elems[1]};
        o += rt.ToStr(rt.Call(enc, Value(), a1)) + L"=" + rt.ToStr(rt.Call(enc, Value(), a2));
    }
    return Value::S(o);
}
NATIVE(USP_forEach) {
    UNUSED;
    for (auto e : ThisUSP(rt, thisV)->elems) {
        if (!e.IsObj()) continue;
        std::vector<Value> a{e.o->elems[1], e.o->elems[0], thisV};
        rt.Call(A(0), A(1), a);
    }
    return Value();
}
NATIVE(USP_entries) { UNUSED; return Value::O(rt.MakeIteratorFromList(ThisUSP(rt, thisV)->elems)); }

NATIVE(URL_ctor) {
    UNUSED;
    std::wstring input = rt.ToStr(A(0));
    std::wstring abs = input;
    if (!A(1).IsUndef()) abs = ResolveUrl(rt.ToStr(A(1)), input);
    else if (!HasScheme(input, nullptr)) rt.Throw(L"TypeError", L"Failed to construct 'URL': Invalid URL");
    Url u = ParseUrl(abs);
    if (!u.ok) rt.Throw(L"TypeError", L"Failed to construct 'URL': Invalid URL");
    Obj* proto = nullptr;
    if (rt.nativeNewTarget) { Value p = rt.Get(Value::O(rt.nativeNewTarget), L"prototype"); if (p.IsObj()) proto = p.o; }
    Obj* o = rt.NewObject(proto);
    std::wstring path = u.path, search;
    size_t q = path.find(L'?');
    if (q != std::wstring::npos) { search = path.substr(q); path = path.substr(0, q); }
    std::wstring href = u.ToString() + (u.fragment.empty() ? L"" : L"#" + u.fragment);
    std::wstring origin = u.Origin();
    size_t hp = origin.find(L"://");
    rt.DefineData(o, L"href", Value::S(href));
    rt.DefineData(o, L"protocol", Value::S(u.scheme + L":"));
    rt.DefineData(o, L"host", Value::S(hp == std::wstring::npos ? L"" : origin.substr(hp + 3)));
    rt.DefineData(o, L"hostname", Value::S(u.host));
    bool def = (u.scheme == L"https" && u.port == 443) || (u.scheme == L"http" && u.port == 80);
    rt.DefineData(o, L"port", Value::S(def || !u.port ? L"" : std::to_wstring(u.port)));
    rt.DefineData(o, L"pathname", Value::S(path));
    rt.DefineData(o, L"search", Value::S(search));
    rt.DefineData(o, L"hash", Value::S(u.fragment.empty() ? L"" : L"#" + u.fragment));
    rt.DefineData(o, L"origin", Value::S(origin));
    std::vector<Value> spArgs{Value::S(search)};
    rt.DefineData(o, L"searchParams", rt.Construct(Value::O(rt.ctors[L"URLSearchParams"]), spArgs));
    return Value::O(o);
}
NATIVE(URL_toString) { UNUSED; return rt.Get(thisV, L"href"); }

// ---------------- Ag API'leri (Headers, Response, Request, fetch, XMLHttpRequest) ----------------

static std::wstring TrimHeader(const std::wstring& s) {
    std::wstring clean;
    clean.reserve(s.size());
    for (wchar_t c : s) {
        if (c == L'\r' || c == L'\n' || c == L'\0') continue;
        if ((c < 0x20 && c != L'\t') || c == 0x7F) continue;
        clean.push_back(c);
    }
    size_t i = 0, j = clean.size();
    while (i < j && iswspace(clean[i])) i++;
    while (j > i && iswspace(clean[j - 1])) j--;
    return clean.substr(i, j - i);
}

static bool IsForbiddenJsRequestHeader(const std::wstring& lowerName) {
    if (lowerName.empty()) return true;
    for (wchar_t c : lowerName) {
        if (c <= 0x20 || c >= 0x7F || c == L':' || c == L';') return true;
    }
    if (StartsWith(lowerName, L"sec-") || StartsWith(lowerName, L"proxy-")) return true;
    return lowerName == L"accept-charset" || lowerName == L"accept-encoding" ||
           lowerName == L"access-control-request-headers" || lowerName == L"access-control-request-method" ||
           lowerName == L"connection" || lowerName == L"content-length" ||
           lowerName == L"cookie" || lowerName == L"cookie2" ||
           lowerName == L"date" || lowerName == L"dnt" || lowerName == L"expect" ||
           lowerName == L"host" || lowerName == L"keep-alive" || lowerName == L"origin" ||
           lowerName == L"referer" || lowerName == L"te" || lowerName == L"trailer" ||
           lowerName == L"transfer-encoding" || lowerName == L"upgrade" ||
           lowerName == L"user-agent" || lowerName == L"via";
}

static bool IsForbiddenResponseHeaderName(const std::wstring& lowerName) {
    return lowerName == L"set-cookie" || lowerName == L"set-cookie2";
}

NATIVE(Headers_ctor) {
    UNUSED;
    Obj* proto = rt.ctors[L"Headers"] ? rt.Get(Value::O(rt.ctors[L"Headers"]), L"prototype").o : nullptr;
    if (rt.nativeNewTarget) { Value p = rt.Get(Value::O(rt.nativeNewTarget), L"prototype"); if (p.IsObj()) proto = p.o; }
    Obj* h = rt.NewObject(proto);
    Value init = A(0);
    if (init.IsObj()) {
        if (init.o->cls == Cls::Array) {
            for (auto& item : init.o->elems) {
                if (item.IsObj() && item.o->cls == Cls::Array && item.o->elems.size() >= 2) {
                    std::vector<Value> appendArgs{item.o->elems[0], item.o->elems[1]};
                    rt.Call(rt.Get(Value::O(h), L"append"), Value::O(h), appendArgs);
                }
            }
        } else {
            for (auto& k : rt.OwnKeys(init.o, true)) {
                std::vector<Value> appendArgs{Value::S(k), rt.Get(init, k)};
                rt.Call(rt.Get(Value::O(h), L"append"), Value::O(h), appendArgs);
            }
        }
    }
    return Value::O(h);
}

NATIVE(Headers_append) {
    UNUSED;
    std::wstring key = TrimHeader(rt.ToStr(A(0)));
    std::wstring val = TrimHeader(rt.ToStr(A(1)));
    if (key.empty()) return Value();
    std::wstring lowerKey = ToLower(key);
    Obj* h = thisV.IsObj() ? thisV.o : nullptr;
    if (!h) return Value();
    for (auto& item : h->elems) {
        if (item.IsObj() && item.o->elems.size() >= 3 && rt.ToStr(item.o->elems[0]) == lowerKey) {
            std::wstring curVal = rt.ToStr(item.o->elems[2]);
            item.o->elems[2] = Value::S(curVal + L", " + val);
            return Value();
        }
    }
    h->elems.push_back(Value::O(rt.NewArrayFrom({Value::S(lowerKey), Value::S(key), Value::S(val)})));
    return Value();
}

NATIVE(Headers_set) {
    UNUSED;
    std::wstring key = TrimHeader(rt.ToStr(A(0)));
    std::wstring val = TrimHeader(rt.ToStr(A(1)));
    if (key.empty()) return Value();
    std::wstring lowerKey = ToLower(key);
    Obj* h = thisV.IsObj() ? thisV.o : nullptr;
    if (!h) return Value();
    for (auto& item : h->elems) {
        if (item.IsObj() && item.o->elems.size() >= 3 && rt.ToStr(item.o->elems[0]) == lowerKey) {
            item.o->elems[1] = Value::S(key);
            item.o->elems[2] = Value::S(val);
            return Value();
        }
    }
    h->elems.push_back(Value::O(rt.NewArrayFrom({Value::S(lowerKey), Value::S(key), Value::S(val)})));
    return Value();
}

NATIVE(Headers_get) {
    UNUSED;
    std::wstring lowerKey = ToLower(TrimHeader(rt.ToStr(A(0))));
    Obj* h = thisV.IsObj() ? thisV.o : nullptr;
    if (!h) return Value::Null_();
    for (auto& item : h->elems) {
        if (item.IsObj() && item.o->elems.size() >= 3 && rt.ToStr(item.o->elems[0]) == lowerKey) {
            return item.o->elems[2];
        }
    }
    return Value::Null_();
}

NATIVE(Headers_has) {
    UNUSED;
    std::wstring lowerKey = ToLower(TrimHeader(rt.ToStr(A(0))));
    Obj* h = thisV.IsObj() ? thisV.o : nullptr;
    if (!h) return Value::B(false);
    for (auto& item : h->elems) {
        if (item.IsObj() && item.o->elems.size() >= 3 && rt.ToStr(item.o->elems[0]) == lowerKey) {
            return Value::B(true);
        }
    }
    return Value::B(false);
}

NATIVE(Headers_delete) {
    UNUSED;
    std::wstring lowerKey = ToLower(TrimHeader(rt.ToStr(A(0))));
    Obj* h = thisV.IsObj() ? thisV.o : nullptr;
    if (!h) return Value();
    for (size_t i = 0; i < h->elems.size(); i++) {
        if (h->elems[i].IsObj() && h->elems[i].o->elems.size() >= 3 && rt.ToStr(h->elems[i].o->elems[0]) == lowerKey) {
            h->elems.erase(h->elems.begin() + i);
            break;
        }
    }
    return Value();
}

NATIVE(Headers_forEach) {
    UNUSED;
    Obj* h = thisV.IsObj() ? thisV.o : nullptr;
    if (!h || !IsCallable(A(0))) return Value();
    Value cb = A(0);
    Value thisArg = A(1).IsUndef() ? thisV : A(1);
    for (auto& item : h->elems) {
        if (item.IsObj() && item.o->elems.size() >= 3) {
            std::vector<Value> callArgs{item.o->elems[2], item.o->elems[0], thisV};
            rt.Call(cb, thisArg, callArgs);
        }
    }
    return Value();
}

NATIVE(Headers_entries) {
    UNUSED;
    Obj* h = thisV.IsObj() ? thisV.o : nullptr;
    std::vector<Value> list;
    if (h) {
        for (auto& item : h->elems) {
            if (item.IsObj() && item.o->elems.size() >= 3) {
                list.push_back(Value::O(rt.NewArrayFrom({item.o->elems[0], item.o->elems[2]})));
            }
        }
    }
    return Value::O(rt.MakeIteratorFromList(list));
}

static void ParseRawHeadersInto(Runtime& rt, Obj* headersObj, const std::wstring& raw) {
    size_t st = 0;
    while (st < raw.size()) {
        size_t e = raw.find(L"\r\n", st);
        if (e == std::wstring::npos) e = raw.find(L'\n', st);
        std::wstring line = (e == std::wstring::npos) ? raw.substr(st) : raw.substr(st, e - st);
        st = (e == std::wstring::npos) ? raw.size() : (raw[e] == L'\r' ? e + 2 : e + 1);
        size_t colon = line.find(L':');
        if (colon != std::wstring::npos && colon > 0) {
            std::wstring k = TrimHeader(line.substr(0, colon));
            if (IsForbiddenResponseHeaderName(ToLower(k))) continue; // Set-Cookie JS'den gizlenir
            std::wstring v = TrimHeader(line.substr(colon + 1));
            std::vector<Value> args{Value::S(k), Value::S(v)};
            rt.Call(rt.Get(Value::O(headersObj), L"append"), Value::O(headersObj), args);
        }
    }
}

static void ProcessResponseCookies(Runtime& rt, const std::wstring& raw) {
    size_t st = 0;
    while (st < raw.size()) {
        size_t e = raw.find(L"\r\n", st);
        if (e == std::wstring::npos) e = raw.find(L'\n', st);
        std::wstring line = (e == std::wstring::npos) ? raw.substr(st) : raw.substr(st, e - st);
        st = (e == std::wstring::npos) ? raw.size() : (raw[e] == L'\r' ? e + 2 : e + 1);
        size_t colon = line.find(L':');
        if (colon != std::wstring::npos) {
            std::wstring k = ToLower(TrimHeader(line.substr(0, colon)));
            if (k == L"set-cookie") {
                SetCookieInternal(rt, TrimHeader(line.substr(colon + 1)), true);
            }
        }
    }
}

NATIVE(Response_text) {
    UNUSED;
    rt.Put(thisV, L"bodyUsed", Value::B(true));
    Obj* p = rt.NewPromise();
    rt.ResolvePromise(p, rt.Get(thisV, L"\x02bodyText"));
    return Value::O(p);
}

NATIVE(Response_json) {
    UNUSED;
    rt.Put(thisV, L"bodyUsed", Value::B(true));
    Obj* p = rt.NewPromise();
    std::wstring text = rt.ToStr(rt.Get(thisV, L"\x02bodyText"));
    try {
        Value jsonObj = rt.Get(Value::O(rt.global), L"JSON");
        Value parseFn = rt.Get(jsonObj, L"parse");
        std::vector<Value> parseArgs{Value::S(text)};
        Value parsed = rt.Call(parseFn, jsonObj, parseArgs);
        rt.ResolvePromise(p, parsed);
    } catch (JSThrow& t) {
        rt.RejectPromise(p, t.v);
    }
    return Value::O(p);
}

NATIVE(Response_blob) {
    UNUSED;
    rt.Put(thisV, L"bodyUsed", Value::B(true));
    Obj* p = rt.NewPromise();

    std::shared_ptr<std::vector<uint8_t>> rawData;
    if (thisV.IsObj() && thisV.o->x && thisV.o->x->bufferData) {
        rawData = thisV.o->x->bufferData;
    } else {
        std::wstring text = rt.ToStr(rt.Get(thisV, L"\x02bodyText"));
        int sz = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), int(text.size()), nullptr, 0, nullptr, nullptr);
        rawData = std::make_shared<std::vector<uint8_t>>(sz > 0 ? sz : 0);
        if (sz > 0) {
            WideCharToMultiByte(CP_UTF8, 0, text.c_str(), int(text.size()), (char*)rawData->data(), sz, nullptr, nullptr);
        }
    }

    Obj* b = rt.NewObject(rt.blobProto ? rt.blobProto : rt.objectProto);
    b->X().bufferData = rawData;
    rt.DefineData(b, L"size", Value::N(double(rawData ? rawData->size() : 0)));
    std::wstring mime = L"text/plain";
    Value hVal = rt.Get(thisV, L"headers");
    if (hVal.IsObj()) {
        std::vector<Value> ctArgs{Value::S(L"content-type")};
        Value ct = rt.Call(rt.Get(hVal, L"get"), hVal, ctArgs);
        if (ct.IsStr()) mime = *ct.s;
    }
    rt.DefineData(b, L"type", Value::S(mime));
    rt.DefineData(b, L"\x02isBlob", Value::B(true), false);
    rt.ResolvePromise(p, Value::O(b));
    return Value::O(p);
}

NATIVE(Response_arrayBuffer) {
    UNUSED;
    rt.Put(thisV, L"bodyUsed", Value::B(true));
    Obj* p = rt.NewPromise();
    if (thisV.IsObj() && thisV.o->x && thisV.o->x->bufferData) {
        auto& src = *thisV.o->x->bufferData;
        Obj* ab = rt.NewArrayBuffer(src.size());
        if (!src.empty() && ab->x && ab->x->bufferData) {
            memcpy(ab->x->bufferData->data(), src.data(), src.size());
        }
        rt.ResolvePromise(p, Value::O(ab));
    } else {
        std::wstring text = rt.ToStr(rt.Get(thisV, L"\x02bodyText"));
        int sz = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), int(text.size()), nullptr, 0, nullptr, nullptr);
        Obj* ab = rt.NewArrayBuffer(sz > 0 ? size_t(sz) : 0);
        if (sz > 0 && ab->x && ab->x->bufferData) {
            WideCharToMultiByte(CP_UTF8, 0, text.c_str(), int(text.size()), (char*)ab->x->bufferData->data(), sz, nullptr, nullptr);
        }
        rt.ResolvePromise(p, Value::O(ab));
    }
    return Value::O(p);
}

NATIVE(Response_clone) {
    UNUSED;
    Obj* r = rt.NewObject(rt.ctors[L"Response"] ? rt.Get(Value::O(rt.ctors[L"Response"]), L"prototype").o : nullptr);
    rt.DefineData(r, L"status", rt.Get(thisV, L"status"));
    rt.DefineData(r, L"statusText", rt.Get(thisV, L"statusText"));
    rt.DefineData(r, L"ok", rt.Get(thisV, L"ok"));
    rt.DefineData(r, L"url", rt.Get(thisV, L"url"));
    rt.DefineData(r, L"headers", rt.Get(thisV, L"headers"));
    rt.DefineData(r, L"type", rt.Get(thisV, L"type"));
    rt.DefineData(r, L"redirected", rt.Get(thisV, L"redirected"));
    rt.DefineData(r, L"bodyUsed", Value::B(false));
    rt.DefineData(r, L"\x02bodyText", rt.Get(thisV, L"\x02bodyText"));
    return Value::O(r);
}

NATIVE(Response_ctor) {
    UNUSED;
    Obj* proto = rt.ctors[L"Response"] ? rt.Get(Value::O(rt.ctors[L"Response"]), L"prototype").o : nullptr;
    if (rt.nativeNewTarget) { Value p = rt.Get(Value::O(rt.nativeNewTarget), L"prototype"); if (p.IsObj()) proto = p.o; }
    Obj* r = rt.NewObject(proto);
    std::wstring body = A(0).IsUndef() ? L"" : rt.ToStr(A(0));
    Value init = A(1);
    double status = 200;
    std::wstring statusText = L"OK";
    Value headersVal;
    if (init.IsObj()) {
        Value st = rt.Get(init, L"status");
        if (st.IsNum()) status = st.n;
        Value stTxt = rt.Get(init, L"statusText");
        if (stTxt.IsStr()) statusText = *stTxt.s;
        headersVal = rt.Get(init, L"headers");
    }
    std::vector<Value> hArgs;
    if (!headersVal.IsUndef()) hArgs.push_back(headersVal);
    Obj* hObj = rt.Construct(Value::O(rt.ctors[L"Headers"]), hArgs).o;
    rt.DefineData(r, L"status", Value::N(status));
    rt.DefineData(r, L"statusText", Value::S(statusText));
    rt.DefineData(r, L"ok", Value::B(status >= 200 && status < 300));
    rt.DefineData(r, L"url", Value::S(L""));
    rt.DefineData(r, L"headers", Value::O(hObj));
    rt.DefineData(r, L"type", Value::S(L"basic"));
    rt.DefineData(r, L"redirected", Value::B(false));
    rt.DefineData(r, L"bodyUsed", Value::B(false));
    rt.DefineData(r, L"\x02bodyText", Value::S(body));
    return Value::O(r);
}

NATIVE(Request_ctor) {
    UNUSED;
    Obj* proto = rt.ctors[L"Request"] ? rt.Get(Value::O(rt.ctors[L"Request"]), L"prototype").o : nullptr;
    if (rt.nativeNewTarget) { Value p = rt.Get(Value::O(rt.nativeNewTarget), L"prototype"); if (p.IsObj()) proto = p.o; }
    Obj* req = rt.NewObject(proto);
    std::wstring url = rt.ToStr(A(0));
    Value init = A(1);
    std::wstring method = L"GET";
    Value headersVal;
    Value bodyVal;
    if (init.IsObj()) {
        Value m = rt.Get(init, L"method");
        if (m.IsStr()) method = ToUpper(*m.s);
        headersVal = rt.Get(init, L"headers");
        bodyVal = rt.Get(init, L"body");
    }
    std::vector<Value> hArgs;
    if (!headersVal.IsUndef()) hArgs.push_back(headersVal);
    Obj* hObj = rt.Construct(Value::O(rt.ctors[L"Headers"]), hArgs).o;
    rt.DefineData(req, L"url", Value::S(url));
    rt.DefineData(req, L"method", Value::S(method));
    rt.DefineData(req, L"headers", Value::O(hObj));
    rt.DefineData(req, L"body", bodyVal);
    return Value::O(req);
}

// ---------------- Ag guvenligi (fetch / XHR) ----------------
// Ayni koken mi? Capraz koken yanitlari yalnizca CORS izniyle sayfaya verilir.
static bool NetSameOrigin(Runtime& rt, const std::wstring& url) {
    if (!rt.host) return false;
    Url a = ParseUrl(url), b = ParseUrl(rt.host->PageUrl());
    return IsSameOrigin(a, b);
}
static std::wstring NetPageOrigin(Runtime& rt) {
    if (!rt.host) return L"null";
    Url b = ParseUrl(rt.host->PageUrl());
    if (!b.ok || (b.scheme != L"http" && b.scheme != L"https")) return L"null";
    return b.Origin();
}
static bool NetRequestAllowed(Runtime& rt, const std::wstring& url) {
    if (!rt.host || !rt.host->CheckRequest(url)) return false;
    Url dst = ParseUrl(url);
    if (!dst.ok || (dst.scheme != L"http" && dst.scheme != L"https")) return false;
    Url page = ParseUrl(rt.host->PageUrl());
    if (page.ok && page.scheme == L"https" && dst.scheme == L"http" && dst.host != L"localhost" && dst.host != L"127.0.0.1" && dst.host != L"[::1]") return false;
    bool pageLocal = !page.ok || page.scheme == L"file" || page.scheme == L"about" || IsPrivateOrLocalHost(page.host);
    if (!pageLocal && IsPrivateOrLocalHost(dst.host)) return false; // SSRF / PNA engeli
    return true;
}
static bool NetCorsAllowed(const std::wstring& rawHeaders, const std::wstring& origin) {
    if (origin.empty()) return false;
    std::wstring low = ToLower(rawHeaders);
    size_t p = low.find(L"\naccess-control-allow-origin:");
    if (p == std::wstring::npos) return false;
    size_t st = p + 30, e = low.find(L'\r', st);
    std::wstring v = Trim(rawHeaders.substr(st, e == std::wstring::npos ? std::wstring::npos : e - st));
    return v == L"*" || (origin != L"null" && ToLower(v) == ToLower(origin));
}


// AbortSignal'in nedeni (yoksa DOMException AbortError)
static Value AbortReason(Runtime& rt, const Value& signal) {
    Value r = signal.IsObj() ? rt.Get(signal, L"reason") : Value();
    if (!r.IsUndef()) return r;
    Value de = rt.Get(Value::O(rt.global), L"DOMException");
    if (de.IsObj() && de.o->IsCallable()) {
        std::vector<Value> a{Value::S(L"The user aborted a request."), Value::S(L"AbortError")};
        return rt.Construct(de, a);
    }
    return Value::O(rt.NewError(L"Error", L"AbortError: The user aborted a request."));
}

// fetch / XHR istek govdesi: dize, ArrayBuffer, TypedArray/DataView, Blob, URLSearchParams, FormData
// autoType: kullanici Content-Type vermediyse kullanilacak tur
static void RequestBodyBytes(Runtime& rt, const Value& b, std::string& out, std::wstring& autoType) {
    out.clear();
    autoType.clear();
    if (b.IsNullish()) return;
    if (b.IsObj()) {
        Obj* o = b.o;
        // FormData (baslangic betigi): cok parcali govdeyi Blob olarak uretir
        Value mp = rt.Get(b, L"\x02multipart");
        if (mp.IsObj() && mp.o->IsCallable()) {
            std::vector<Value> none;
            Value r = rt.Call(mp, b, none);
            if (r.IsObj()) {
                Value blob = rt.Get(r, L"blob");
                autoType = rt.ToStr(rt.Get(r, L"type"));
                if (blob.IsObj() && blob.o->x && blob.o->x->bufferData) out.assign(blob.o->x->bufferData->begin(), blob.o->x->bufferData->end());
                return;
            }
        }
        if ((o->cls == Cls::ArrayBuffer || o->cls == Cls::TypedArray || o->cls == Cls::DataView) && o->x && o->x->bufferData) {
            size_t off = o->cls == Cls::ArrayBuffer ? 0 : o->x->byteOffset;
            size_t len = o->cls == Cls::ArrayBuffer ? o->x->bufferData->size() : o->x->byteLength;
            if (off + len > o->x->bufferData->size()) len = off < o->x->bufferData->size() ? o->x->bufferData->size() - off : 0;
            out.assign(reinterpret_cast<const char*>(o->x->bufferData->data()) + off, len);
            return;
        }
        if (rt.Get(b, L"\x02isBlob").b && o->x && o->x->bufferData) {
            out.assign(o->x->bufferData->begin(), o->x->bufferData->end());
            Value t = rt.Get(b, L"type");
            if (t.IsStr()) autoType = *t.s;
            return;
        }
        Value usp = rt.ctors.count(L"URLSearchParams") ? Value::O(rt.ctors[L"URLSearchParams"]) : Value();
        if (usp.IsObj() && rt.InstanceOf(b, usp)) autoType = L"application/x-www-form-urlencoded;charset=UTF-8";
    } else {
        autoType = L"text/plain;charset=UTF-8";
    }
    out = ToUtf8(rt.ToStr(b));
}
// data: adresi -> bayt + MIME (RFC 2397; ;base64 ya da yuzde kodlu)
static bool DecodeDataUrl(const std::wstring& url, std::vector<uint8_t>& out, std::wstring& mime) {
    size_t comma = url.find(L',');
    if (comma == std::wstring::npos || url.size() < 5) return false;
    std::wstring meta = url.substr(5, comma - 5);
    bool b64 = false;
    if (meta.size() >= 7 && ToLower(meta.substr(meta.size() - 7)) == L";base64") { b64 = true; meta.resize(meta.size() - 7); }
    mime = meta.empty() || meta[0] == L';' ? L"text/plain;charset=US-ASCII" + meta : meta;
    // yuzde kodunu coz (UTF-8 bayt olarak)
    std::string raw;
    for (size_t i = comma + 1; i < url.size(); i++) {
        wchar_t c = url[i];
        auto hx = [](wchar_t h) -> int { return h >= L'0' && h <= L'9' ? h - L'0' : h >= L'a' && h <= L'f' ? h - L'a' + 10 : h >= L'A' && h <= L'F' ? h - L'A' + 10 : -1; };
        if (c == L'%' && i + 2 < url.size() && hx(url[i + 1]) >= 0 && hx(url[i + 2]) >= 0) { raw += char(hx(url[i + 1]) * 16 + hx(url[i + 2])); i += 2; }
        else if (c < 0x80) raw += char(c);
        else { std::string u = ToUtf8(std::wstring(1, c)); raw += u; }
    }
    if (raw.size() > 64u * 1024 * 1024) return false;
    if (!b64) { out.assign(raw.begin(), raw.end()); return true; }
    out.clear(); out.reserve(raw.size() * 3 / 4);
    uint32_t acc = 0; int bits = 0;
    for (char ch : raw) {
        int v;
        if (ch >= 'A' && ch <= 'Z') v = ch - 'A'; else if (ch >= 'a' && ch <= 'z') v = ch - 'a' + 26;
        else if (ch >= '0' && ch <= '9') v = ch - '0' + 52; else if (ch == '+' || ch == '-') v = 62; else if (ch == '/' || ch == '_') v = 63;
        else if (ch == '=' ) break; else if (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r' || ch == '\f') continue; else return false;
        acc = (acc << 6) | uint32_t(v); bits += 6;
        if (bits >= 8) { bits -= 8; out.push_back(uint8_t((acc >> bits) & 0xFF)); }
    }
    return true;
}

// ---------------- WebSocket koprusu (ag: net.cpp WsOpen/WsReceive) ----------------
// Baglanti ve her ileti alimi Host::RunAsync ile is parcaciginda beklenir; sonuc sayfa is parcaciginda
// ws['\x02ev'](tur, ...) ile JS tarafina (uyumluluk paketi) verilir. Sayfa kapaninca kayit silinir ve
// bekleyen alma iptal edilir (WsEntry yikicisi).
struct WsBridge {
    std::shared_ptr<WsConn> conn;
    bool closeRequested = false;
    int closeCode = 1000;
    std::string closeReason;
    uint64_t pin = 0;
};
struct WsEntry {
    std::shared_ptr<WsBridge> b;
    ~WsEntry() { if (b && b->conn) WsAbort(*b->conn); }
};
static std::shared_ptr<WsBridge> WsFind(Runtime& rt, int id) {
    auto it = rt.hostObjs.find(id);
    if (it == rt.hostObjs.end() || !it->second) return nullptr;
    return std::static_pointer_cast<WsEntry>(it->second)->b;
}
// ws['\x02ev'](args...) cagir (nesne yeniden sabitlenir: cagrida GC olabilir)
static void WsEmit(Runtime& rt, std::shared_ptr<WsBridge> b, const Value& wsObj, std::vector<Value> args, bool keep) {
    if (keep) b->pin = rt.Pin({wsObj});
    Value f = rt.Get(wsObj, L"\x02" L"ev");
    if (f.IsObj() && f.o->IsCallable()) rt.Call(f, wsObj, args);
}
static void WsFinish(Runtime& rt, int id) { rt.hostObjs.erase(id); }

static void WsReceiveNext(Runtime& rt, int id, std::shared_ptr<WsBridge> b) {
    struct Rx { int rc = -1; std::string data; bool binary = false; int code = 1006; std::string reason; };
    auto rx = std::make_shared<Rx>();
    auto conn = b->conn;
    Runtime* rp = &rt;
    bool started = rt.host && rt.host->RunAsync(
        [rx, conn]() { rx->rc = WsReceive(*conn, rx->data, rx->binary, rx->code, rx->reason); },
        [rp, id, b, rx]() {
            std::vector<Value> v = rp->Unpin(b->pin);
            if (v.empty()) return;
            Value ws = v[0];
            rp->RunHostTask(L"WebSocket", [&]() {
                if (rx->rc == 0) {
                    Value data;
                    if (rx->binary) data = Value::O(rp->NewArrayBufferFrom(rx->data.data(), rx->data.size()));
                    else data = Value::S(FromUtf8(reinterpret_cast<const uint8_t*>(rx->data.data()), rx->data.size()));
                    WsEmit(*rp, b, ws, {Value::S(L"message"), data}, true);
                    WsReceiveNext(*rp, id, b);
                } else if (rx->rc == 1) {
                    WsEmit(*rp, b, ws, {Value::S(L"close"), Value::N(rx->code), Value::S(FromUtf8(reinterpret_cast<const uint8_t*>(rx->reason.data()), rx->reason.size())), Value::B(true)}, false);
                    WsFinish(*rp, id);
                } else {
                    if (!b->closeRequested) WsEmit(*rp, b, ws, {Value::S(L"error")}, false);
                    WsEmit(*rp, b, ws, {Value::S(L"close"), Value::N(1006), Value::S(L""), Value::B(false)}, false);
                    WsFinish(*rp, id);
                }
            });
        });
    if (!started) {
        std::vector<Value> v = rt.Unpin(b->pin);
        if (!v.empty()) {
            WsEmit(rt, b, v[0], {Value::S(L"error")}, false);
            WsEmit(rt, b, v[0], {Value::S(L"close"), Value::N(1006), Value::S(L""), Value::B(false)}, false);
        }
        WsFinish(rt, id);
    }
}

// \x02wsOpen(ws, url, protokoller) -> kimlik (0: baslatilamadi, JS hata olayini kendisi atar)
NATIVE(Win_wsOpen) {
    UNUSED;
    if (!rt.host || !A(0).IsObj()) return Value::N(0);
    std::wstring url = rt.ToStr(A(1)), protocols = rt.ToStr(A(2));
    std::wstring httpUrl = StartsWith(url, L"wss://") ? L"https://" + url.substr(6) : StartsWith(url, L"ws://") ? L"http://" + url.substr(5) : url;
    if (!NetRequestAllowed(rt, httpUrl)) return Value::N(0);
    std::wstring origin = NetPageOrigin(rt), extra;
    if (NetSameOrigin(rt, httpUrl) && !rt.cookies.empty()) {
        std::wstring ck;
        double now = rt.Now();
        bool dstSecure = ParseUrl(httpUrl).IsSecure();
        for (auto& kv : rt.cookies)
            if ((kv.second.expires < 0 || kv.second.expires > now) && (!kv.second.secure || dstSecure)) {
                if (!ck.empty()) ck += L"; ";
                ck += kv.first + L"=" + kv.second.value;
            }
        if (!ck.empty()) extra = L"Cookie: " + ck + L"\r\n";
    }
    int id = rt.nextHostObj++;
    auto b = std::make_shared<WsBridge>();
    auto entry = std::make_shared<WsEntry>();
    entry->b = b;
    rt.hostObjs[id] = entry;
    b->pin = rt.Pin({A(0)});
    auto res = std::make_shared<WsOpenResult>();
    Runtime* rp = &rt;
    bool started = rt.host->RunAsync(
        [res, url, protocols, origin, extra]() { *res = WsOpen(url, protocols, origin, extra); },
        [rp, id, b, res]() {
            std::vector<Value> v = rp->Unpin(b->pin);
            if (v.empty()) return;
            Value ws = v[0];
            rp->RunHostTask(L"WebSocket", [&]() {
                if (!rp->hostObjs.count(id) || !res->conn) {
                    WsEmit(*rp, b, ws, {Value::S(L"error")}, false);
                    WsEmit(*rp, b, ws, {Value::S(L"close"), Value::N(1006), Value::S(L""), Value::B(false)}, false);
                    WsFinish(*rp, id);
                    return;
                }
                b->conn = res->conn;
                if (b->closeRequested) {   // baglanirken close(): baglantiyi hic acmadan kes
                    WsAbort(*b->conn);
                    WsEmit(*rp, b, ws, {Value::S(L"error")}, false);
                    WsEmit(*rp, b, ws, {Value::S(L"close"), Value::N(1006), Value::S(L""), Value::B(false)}, false);
                    WsFinish(*rp, id);
                    return;
                }
                WsEmit(*rp, b, ws, {Value::S(L"open"), Value::S(res->protocol)}, true);
                WsReceiveNext(*rp, id, b);
            });
        });
    if (!started) { rt.Unpin(b->pin); rt.hostObjs.erase(id); return Value::N(0); }
    return Value::N(id);
}

// \x02wsSend(kimlik, veri) -> true/false (dize: metin cercevesi, diger: ikili)
NATIVE(Win_wsSend) {
    UNUSED;
    auto b = WsFind(rt, int(rt.ToNum(A(0))));
    if (!b || !b->conn || b->closeRequested) return Value::B(false);
    std::string bytes;
    bool binary = !A(1).IsStr();
    if (binary) { std::wstring t; RequestBodyBytes(rt, A(1), bytes, t); }
    else bytes = ToUtf8(*A(1).s);
    return Value::B(WsSend(*b->conn, bytes, binary));
}

// \x02wsClose(kimlik, kod, neden)
NATIVE(Win_wsClose) {
    UNUSED;
    auto b = WsFind(rt, int(rt.ToNum(A(0))));
    if (!b || b->closeRequested) return Value();
    b->closeRequested = true;
    b->closeCode = A(1).IsUndef() ? 1000 : int(rt.ToNum(A(1)));
    b->closeReason = ToUtf8(A(2).IsUndef() ? std::wstring() : rt.ToStr(A(2)));
    if (b->conn) WsClose(*b->conn, b->closeCode, b->closeReason);
    return Value();
}

// \x02wsAbort(kimlik): kapatma el sikismasi zaman asimi -> hemen kes
NATIVE(Win_wsAbort) {
    UNUSED;
    auto b = WsFind(rt, int(rt.ToNum(A(0))));
    if (b && b->conn) { b->closeRequested = true; WsAbort(*b->conn); }
    return Value();
}

// Worker/importScripts icin esanli betik metni yukleme: blob:, data:, http(s)
NATIVE(Win_loadScriptText) {
    UNUSED;
    std::wstring url = rt.ToStr(A(0));
    if (StartsWith(url, L"data:")) {
        std::vector<uint8_t> b; std::wstring mime;
        if (!DecodeDataUrl(url, b, mime)) rt.Throw(L"TypeError", L"Failed to load script: invalid data: URL");
        return Value::S(FromUtf8(b.data(), b.size()));
    }
    if (StartsWith(url, L"blob:")) {
        auto it = rt.objectUrls.find(url);
        if (it == rt.objectUrls.end()) rt.Throw(L"TypeError", L"Failed to load script: blob URL not found");
        Obj* t = it->second;
        if (!t || !t->x || !t->x->bufferData) return Value::S(L"");
        return Value::S(FromUtf8(t->x->bufferData->data(), t->x->bufferData->size()));
    }
    if (rt.host && !StartsWith(url, L"http://") && !StartsWith(url, L"https://")) url = rt.host->Resolve(url);
    if (!NetRequestAllowed(rt, url)) rt.Throw(L"TypeError", L"Failed to load script: blocked by merOS Shield (" + url + L")");
    FetchOptions opt;
    if (rt.host) opt.referer = ReferrerFor(rt.host->PageUrl(), url);
    FetchResult res = Fetch(url, 24 * 1024 * 1024, nullptr, 0, &opt);
    if (!res.ok || res.status >= 400) rt.Throw(L"TypeError", L"Failed to load script: " + url);
    return Value::S(DecodeBody(res.body, res.contentType));
}

// Modul Worker: kaynagi verilen adresle modul olarak calistir (goreli import'lar bu adrese gore cozulur)
NATIVE(Win_runModuleSource) {
    UNUSED;
    std::wstring src = rt.ToStr(A(0)), url = rt.ToStr(A(1));
    return Value::B(rt.RunModule(src, url));
}

NATIVE(Win_fetch) {
    UNUSED;
    Obj* promise = rt.NewPromise();

    std::wstring url;
    Value input = A(0);
    Value init = A(1);

    if (input.IsObj() && rt.HasProperty(input.o, L"url")) {
        url = rt.ToStr(rt.Get(input, L"url"));
    } else {
        url = rt.ToStr(input);
    }

    if (StartsWith(url, L"blob:") || StartsWith(url, L"data:")) {
        std::shared_ptr<std::vector<uint8_t>> rawData;
        std::wstring mime = L"application/octet-stream";
        if (StartsWith(url, L"data:")) {
            rawData = std::make_shared<std::vector<uint8_t>>();
            if (!DecodeDataUrl(url, *rawData, mime)) {
                rt.RejectPromise(promise, Value::O(rt.NewError(L"TypeError", L"Failed to fetch: invalid data: URL")));
                return Value::O(promise);
            }
        } else {
            auto it = rt.objectUrls.find(url);
            if (it == rt.objectUrls.end()) {
                rt.RejectPromise(promise, Value::O(rt.NewError(L"TypeError", L"Failed to fetch blob: URL not found")));
                return Value::O(promise);
            }
            Obj* target = it->second;
            if (target && target->x && target->x->bufferData) {
                rawData = target->x->bufferData;
            }
            if (target) {
                Value tVal = rt.Get(Value::O(target), L"type");
                if (tVal.IsStr() && !tVal.s->empty()) mime = *tVal.s;
            }
        }
        std::wstring bodyText;
        if (rawData && !rawData->empty()) {
            bodyText = FromUtf8(rawData->data(), rawData->size());
        }
        std::vector<Value> respArgs{Value::S(bodyText)};
        Obj* resp = rt.Construct(Value::O(rt.ctors[L"Response"]), respArgs).o;
        resp->X().bufferData = rawData;
        rt.DefineData(resp, L"status", Value::N(200));
        rt.DefineData(resp, L"statusText", Value::S(L"OK"));
        rt.DefineData(resp, L"ok", Value::B(true));
        rt.DefineData(resp, L"url", Value::S(url));
        rt.DefineData(resp, L"\x02bodyText", Value::S(bodyText));
        Value hVal = rt.Get(Value::O(resp), L"headers");
        if (hVal.IsObj()) {
            std::vector<Value> ctArgs{Value::S(L"content-type"), Value::S(mime)};
            rt.Call(rt.Get(hVal, L"set"), hVal, ctArgs);
        }
        rt.ResolvePromise(promise, Value::O(resp));
        return Value::O(promise);
    }

    if (rt.host && !StartsWith(url, L"http://") && !StartsWith(url, L"https://")) {
        url = rt.host->Resolve(url);
    }
    if (!NetRequestAllowed(rt, url)) {
        rt.RejectPromise(promise, Value::O(rt.NewError(L"TypeError", L"Failed to fetch: blocked by merOS Shield (" + url + L")")));
        return Value::O(promise);
    }
    const bool sameOrigin = NetSameOrigin(rt, url);

    FetchOptions opt;
    std::wstring bodyAutoType;
    opt.method = L"GET";
    if (rt.host) opt.referer = ReferrerFor(rt.host->PageUrl(), url);
    if (!sameOrigin) opt.extraHeaders += L"Origin: " + NetPageOrigin(rt) + L"\r\n";

    auto appendReqHeader = [&](const std::wstring& rawK, const std::wstring& rawV) {
        std::wstring hk = TrimHeader(rawK);
        std::wstring hv = TrimHeader(rawV);
        std::wstring lk = ToLower(hk);
        if (IsForbiddenJsRequestHeader(lk)) return;
        if (lk == L"content-type") opt.contentType = hv;
        opt.extraHeaders += hk + L": " + hv + L"\r\n";
    };

    if (init.IsObj()) {
        Value m = rt.Get(init, L"method");
        if (m.IsStr() && !m.s->empty()) opt.method = ToUpper(TrimHeader(*m.s));

        Value b = rt.Get(init, L"body");
        RequestBodyBytes(rt, b, opt.body, bodyAutoType);

        Value h = rt.Get(init, L"headers");
        if (h.IsObj()) {
            if (h.o->cls == Cls::Array) {
                for (auto& item : h.o->elems) {
                    if (item.IsObj() && item.o->elems.size() >= 2) {
                        appendReqHeader(rt.ToStr(item.o->elems[0]), rt.ToStr(item.o->elems[1]));
                    }
                }
            } else if (!h.o->elems.empty() && h.o->elems[0].IsObj() && h.o->elems[0].o->elems.size() >= 3) {
                for (auto& item : h.o->elems) {
                    if (item.IsObj() && item.o->elems.size() >= 3) {
                        appendReqHeader(rt.ToStr(item.o->elems[1]), rt.ToStr(item.o->elems[2]));
                    }
                }
            } else {
                for (auto& k : rt.OwnKeys(h.o, true)) {
                    appendReqHeader(k, rt.ToStr(rt.Get(h, k)));
                }
            }
        }
    }

    if (sameOrigin && !rt.cookies.empty()) {
        std::wstring ckHeader;
        double now = rt.Now();
        bool dstSecure = ParseUrl(url).IsSecure();
        for (auto& kv : rt.cookies) {
            if ((kv.second.expires < 0 || kv.second.expires > now) && (!kv.second.secure || dstSecure)) {
                if (!ckHeader.empty()) ckHeader += L"; ";
                ckHeader += kv.first + L"=" + kv.second.value;
            }
        }
        if (!ckHeader.empty()) opt.extraHeaders += L"Cookie: " + ckHeader + L"\r\n";
    }

    if (opt.contentType.empty() && !bodyAutoType.empty() && opt.method != L"GET" && opt.method != L"HEAD") opt.contentType = bodyAutoType;
    Value signal = init.IsObj() ? rt.Get(init, L"signal") : Value();
    if (signal.IsObj() && rt.Truthy(rt.Get(signal, L"aborted"))) {
        rt.RejectPromise(promise, AbortReason(rt, signal));
        return Value::O(promise);
    }
    const std::wstring pageOrigin = NetPageOrigin(rt);
    // Tamamlanma: sekmenin is parcaciginda (async ise RunHostTask icinde)
    auto finish = [sameOrigin, url, pageOrigin](Runtime& rt, Obj* promise, const Value& signal, FetchResult& res) {
        if (signal.IsObj() && rt.Truthy(rt.Get(signal, L"aborted"))) { rt.RejectPromise(promise, AbortReason(rt, signal)); return; }
        if (!res.ok) {
            rt.RejectPromise(promise, Value::O(rt.NewError(L"TypeError", L"Failed to fetch: " + NetErrorText(res.error))));
        } else if (!sameOrigin && !NetCorsAllowed(res.rawHeaders, pageOrigin)) {
            rt.RejectPromise(promise, Value::O(rt.NewError(L"TypeError", L"Failed to fetch: CORS policy (no Access-Control-Allow-Origin) " + url)));
        } else {
            if (sameOrigin) ProcessResponseCookies(rt, res.rawHeaders);
            std::wstring bodyText = DecodeBody(res.body, res.contentType);
            std::vector<Value> respArgs{Value::S(bodyText)};
            Obj* resp = rt.Construct(Value::O(rt.ctors[L"Response"]), respArgs).o;
            resp->X().bufferData = std::make_shared<std::vector<uint8_t>>(res.body.begin(), res.body.end());
            rt.DefineData(resp, L"status", Value::N(double(res.status)));
            rt.DefineData(resp, L"statusText", Value::S(res.statusText));
            rt.DefineData(resp, L"ok", Value::B(res.status >= 200 && res.status < 300));
            rt.DefineData(resp, L"url", Value::S(res.finalUrl));
            rt.DefineData(resp, L"\x02bodyText", Value::S(bodyText));
            Value hVal = rt.Get(Value::O(resp), L"headers");
            if (hVal.IsObj()) ParseRawHeadersInto(rt, hVal.o, res.rawHeaders);
            rt.ResolvePromise(promise, Value::O(resp));
        }
    };
    auto res = std::make_shared<FetchResult>();
    if (rt.host) {
        // Arka planda: sekme donmaz, istekler paralel gider
        uint64_t pin = rt.Pin({Value::O(promise), signal});
        Runtime* rp = &rt;
        if (rt.host->RunAsync([res, url, opt]() { *res = Fetch(url, 24 * 1024 * 1024, nullptr, 0, &opt); },
                              [rp, res, pin, finish]() {
                                  std::vector<Value> v = rp->Unpin(pin);
                                  if (v.size() < 2 || !v[0].IsObj()) return;
                                  Obj* pr = v[0].o;
                                  Value sig = v[1];
                                  rp->RunHostTask(L"fetch", [&]() { finish(*rp, pr, sig, *res); });
                              }))
            return Value::O(promise);
        rt.Unpin(pin);
    }
    *res = Fetch(url, 24 * 1024 * 1024, nullptr, 0, &opt);
    finish(rt, promise, signal, *res);
    return Value::O(promise);
}

// ---------------- XMLHttpRequest ----------------

static void FireXHREvent(Runtime& rt, Obj* xhr, const std::wstring& type) {
    Obj* ev = MakeEvent(rt, type, false, false);
    rt.Put(Value::O(ev), L"target", Value::O(xhr));
    rt.Put(Value::O(ev), L"currentTarget", Value::O(xhr));
    Value handler = rt.Get(Value::O(xhr), L"on" + type);
    if (IsCallable(handler)) {
        std::vector<Value> args{Value::O(ev)};
        rt.Call(handler, Value::O(xhr), args);
    }
    if (xhr->x) {
        auto ls = xhr->x->listeners;
        for (auto& l : ls) {
            if (l.type == type && IsCallable(l.fn)) {
                std::vector<Value> args{Value::O(ev)};
                rt.Call(l.fn, Value::O(xhr), args);
            }
        }
    }
}

NATIVE(XHR_ctor) {
    UNUSED;
    Obj* proto = rt.ctors[L"XMLHttpRequest"] ? rt.Get(Value::O(rt.ctors[L"XMLHttpRequest"]), L"prototype").o : nullptr;
    if (rt.nativeNewTarget) { Value p = rt.Get(Value::O(rt.nativeNewTarget), L"prototype"); if (p.IsObj()) proto = p.o; }
    Obj* xhr = rt.NewObject(proto);
    rt.DefineData(xhr, L"readyState", Value::N(0));
    rt.DefineData(xhr, L"status", Value::N(0));
    rt.DefineData(xhr, L"statusText", Value::S(L""));
    rt.DefineData(xhr, L"responseText", Value::S(L""));
    rt.DefineData(xhr, L"response", Value::S(L""));
    rt.DefineData(xhr, L"responseType", Value::S(L""));
    rt.DefineData(xhr, L"responseURL", Value::S(L""));
    rt.DefineData(xhr, L"timeout", Value::N(0));
    rt.DefineData(xhr, L"withCredentials", Value::B(false));
    Obj* upload = rt.NewObject(rt.eventTargetProto);
    rt.DefineData(xhr, L"upload", Value::O(upload));
    return Value::O(xhr);
}

NATIVE(XHR_open) {
    UNUSED;
    Obj* xhr = thisV.IsObj() ? thisV.o : nullptr;
    if (!xhr) rt.Throw(L"TypeError", L"Illegal invocation");
    std::wstring method = ToUpper(TrimHeader(rt.ToStr(A(0))));
    std::wstring url = rt.ToStr(A(1));
    bool isAsync = A(2).IsUndef() ? true : rt.Truthy(A(2));
    rt.Put(thisV, L"\x02method", Value::S(method));
    rt.Put(thisV, L"\x02url", Value::S(url));
    rt.Put(thisV, L"\x02async", Value::B(isAsync));
    rt.Put(thisV, L"\x02headers", Value::O(rt.NewArray(0)));
    rt.Put(thisV, L"\x02gen", Value::N(rt.ToNum(rt.Get(thisV, L"\x02gen")) + 1));
    rt.Put(thisV, L"readyState", Value::N(1));
    FireXHREvent(rt, xhr, L"readystatechange");
    return Value();
}

NATIVE(XHR_setRequestHeader) {
    UNUSED;
    Obj* xhr = thisV.IsObj() ? thisV.o : nullptr;
    if (!xhr) rt.Throw(L"TypeError", L"Illegal invocation");
    if (rt.ToNum(rt.Get(thisV, L"readyState")) != 1) {
        rt.Throw(L"Error", L"InvalidStateError: XMLHttpRequest is not opened");
    }
    std::wstring k = TrimHeader(rt.ToStr(A(0))), v = TrimHeader(rt.ToStr(A(1)));
    if (IsForbiddenJsRequestHeader(ToLower(k))) return Value(); // yasakli basliklari sessizce yoksay (WHATWG XHR spec)
    Value hVal = rt.Get(thisV, L"\x02headers");
    if (hVal.IsObj() && hVal.o->cls == Cls::Array) {
        hVal.o->elems.push_back(Value::O(rt.NewArrayFrom({Value::S(k), Value::S(v)})));
    }
    return Value();
}

NATIVE(XHR_send) {
    UNUSED;
    Obj* xhr = thisV.IsObj() ? thisV.o : nullptr;
    if (!xhr) rt.Throw(L"TypeError", L"Illegal invocation");
    if (rt.ToNum(rt.Get(thisV, L"readyState")) != 1) {
        rt.Throw(L"Error", L"InvalidStateError: XMLHttpRequest is not opened");
    }

    std::wstring url = rt.ToStr(rt.Get(thisV, L"\x02url"));
    if (rt.host && !StartsWith(url, L"http://") && !StartsWith(url, L"https://")) {
        url = rt.host->Resolve(url);
    }
    const bool policyOk = NetRequestAllowed(rt, url);
    const bool sameOrigin = NetSameOrigin(rt, url);

    FetchOptions opt;
    opt.method = rt.ToStr(rt.Get(thisV, L"\x02method"));
    if (rt.host) opt.referer = ReferrerFor(rt.host->PageUrl(), url);
    if (!sameOrigin) opt.extraHeaders += L"Origin: " + NetPageOrigin(rt) + L"\r\n";
    if (opt.method.empty()) opt.method = L"GET";

    std::wstring bodyAutoType;
    if (opt.method != L"GET" && opt.method != L"HEAD") RequestBodyBytes(rt, A(0), opt.body, bodyAutoType);

    Value hVal = rt.Get(thisV, L"\x02headers");
    if (hVal.IsObj() && hVal.o->cls == Cls::Array) {
        for (auto& item : hVal.o->elems) {
            if (item.IsObj() && item.o->elems.size() >= 2) {
                std::wstring hk = TrimHeader(rt.ToStr(item.o->elems[0]));
                std::wstring hv = TrimHeader(rt.ToStr(item.o->elems[1]));
                std::wstring lk = ToLower(hk);
                if (IsForbiddenJsRequestHeader(lk)) continue;
                if (lk == L"content-type") opt.contentType = hv;
                opt.extraHeaders += hk + L": " + hv + L"\r\n";
            }
        }
    }

    if (sameOrigin && !rt.cookies.empty()) {
        std::wstring ckHeader;
        double now = rt.Now();
        bool dstSecure = ParseUrl(url).IsSecure();
        for (auto& kv : rt.cookies) {
            if ((kv.second.expires < 0 || kv.second.expires > now) && (!kv.second.secure || dstSecure)) {
                if (!ckHeader.empty()) ckHeader += L"; ";
                ckHeader += kv.first + L"=" + kv.second.value;
            }
        }
        if (!ckHeader.empty()) opt.extraHeaders += L"Cookie: " + ckHeader + L"\r\n";
    }

    if (opt.contentType.empty() && !bodyAutoType.empty()) opt.contentType = bodyAutoType;
    const std::wstring pageOrigin = NetPageOrigin(rt);
    // XHR kimligi: open()/abort() sonrasi gelen eski sonuc yok sayilir
    double gen = rt.ToNum(rt.Get(thisV, L"\x02gen")) + 1;
    if (std::isnan(gen)) gen = 1;
    rt.Put(thisV, L"\x02gen", Value::N(gen));
    auto finish = [sameOrigin, pageOrigin](Runtime& rt, Obj* xhr, FetchResult& res) {
        Value xv = Value::O(xhr);
        if (res.ok && !sameOrigin && !NetCorsAllowed(res.rawHeaders, pageOrigin)) res.ok = false; // CORS
        if (!res.ok) {
            rt.Put(xv, L"readyState", Value::N(4));
            rt.Put(xv, L"status", Value::N(0));
            rt.Put(xv, L"statusText", Value::S(L""));
            FireXHREvent(rt, xhr, L"readystatechange");
            FireXHREvent(rt, xhr, L"error");
            FireXHREvent(rt, xhr, L"loadend");
        } else {
            if (sameOrigin) ProcessResponseCookies(rt, res.rawHeaders);
            std::wstring bodyText = DecodeBody(res.body, res.contentType);
            rt.Put(xv, L"readyState", Value::N(2));
            rt.Put(xv, L"status", Value::N(double(res.status)));
            rt.Put(xv, L"statusText", Value::S(res.statusText));
            rt.Put(xv, L"responseURL", Value::S(res.finalUrl));
            rt.Put(xv, L"\x02rawHeaders", Value::S(res.rawHeaders));
            FireXHREvent(rt, xhr, L"readystatechange");

            rt.Put(xv, L"readyState", Value::N(3));
            FireXHREvent(rt, xhr, L"readystatechange");

            rt.Put(xv, L"readyState", Value::N(4));
            rt.Put(xv, L"responseText", Value::S(bodyText));
            std::wstring rType = rt.ToStr(rt.Get(xv, L"responseType"));
            if (rType == L"json") {
                try {
                    Value jsonObj = rt.Get(Value::O(rt.global), L"JSON");
                    Value parseFn = rt.Get(jsonObj, L"parse");
                    std::vector<Value> parseArgs{Value::S(bodyText)};
                    rt.Put(xv, L"response", rt.Call(parseFn, jsonObj, parseArgs));
                } catch (...) {
                    rt.Put(xv, L"response", Value::Null_());
                }
            } else if (rType == L"arraybuffer") {
                Obj* ab = rt.NewArrayBufferFrom(res.body.data(), res.body.size());
                rt.Put(xv, L"response", Value::O(ab));
            } else if (rType == L"blob" && rt.ctors.count(L"Blob")) {
                Obj* u8 = rt.NewTypedArray(TypedKind::Uint8, res.body.size());
                if (!res.body.empty() && u8->x && u8->x->bufferData) memcpy(u8->x->bufferData->data() + u8->x->byteOffset, res.body.data(), res.body.size());
                Obj* opts = rt.NewObject();
                rt.DefineData(opts, L"type", Value::S(res.contentType));
                std::vector<Value> ba{Value::O(rt.NewArrayFrom({Value::O(u8)})), Value::O(opts)};
                rt.Put(xv, L"response", rt.Construct(Value::O(rt.ctors[L"Blob"]), ba));
            } else if (rType == L"document") {
                Value dp = rt.Get(Value::O(rt.global), L"DOMParser");
                Value doc = Value::Null_();
                if (dp.IsObj() && dp.o->IsCallable()) {
                    std::vector<Value> none;
                    Value parser = rt.Construct(dp, none);
                    std::vector<Value> pa{Value::S(bodyText), Value::S(res.contentType.find(L"xml") != std::wstring::npos ? L"application/xml" : L"text/html")};
                    doc = rt.Call(rt.Get(parser, L"parseFromString"), parser, pa);
                }
                rt.Put(xv, L"response", doc);
                rt.Put(xv, L"responseXML", doc);
            } else {
                rt.Put(xv, L"response", Value::S(bodyText));
            }

            FireXHREvent(rt, xhr, L"readystatechange");
            FireXHREvent(rt, xhr, L"load");
            FireXHREvent(rt, xhr, L"loadend");
        }
    };
    auto res = std::make_shared<FetchResult>();
    bool isAsync = rt.Truthy(rt.Get(thisV, L"\x02async"));
    if (isAsync && policyOk && rt.host) {
        uint64_t pin = rt.Pin({thisV});
        Runtime* rp = &rt;
        if (rt.host->RunAsync([res, url, opt]() { *res = Fetch(url, 24 * 1024 * 1024, nullptr, 0, &opt); },
                              [rp, res, pin, finish, gen]() {
                                  std::vector<Value> v = rp->Unpin(pin);
                                  if (v.empty() || !v[0].IsObj()) return;
                                  Obj* x = v[0].o;
                                  if (rp->ToNum(rp->Get(v[0], L"\x02gen")) != gen) return;   // iptal edildi / yeniden acildi
                                  rp->RunHostTask(L"XMLHttpRequest", [&]() { finish(*rp, x, *res); });
                              }))
            return Value();
        rt.Unpin(pin);
    }
    if (policyOk) *res = Fetch(url, 24 * 1024 * 1024, nullptr, 0, &opt);
    finish(rt, xhr, *res);
    return Value();
}

NATIVE(XHR_abort) {
    UNUSED;
    Obj* xhr = thisV.IsObj() ? thisV.o : nullptr;
    if (!xhr) rt.Throw(L"TypeError", L"Illegal invocation");
    double st = rt.ToNum(rt.Get(thisV, L"readyState"));
    rt.Put(thisV, L"\x02gen", Value::N(rt.ToNum(rt.Get(thisV, L"\x02gen")) + 1));
    rt.Put(thisV, L"readyState", Value::N(0));
    if (st == 0 || st == 4) return Value();
    FireXHREvent(rt, xhr, L"abort");
    FireXHREvent(rt, xhr, L"loadend");
    return Value();
}

NATIVE(XHR_getAllResponseHeaders) {
    UNUSED;
    Value v = rt.Get(thisV, L"\x02rawHeaders");
    if (!v.IsStr()) return Value::S(L"");
    const std::wstring& raw = *v.s;
    std::wstring filtered;
    size_t st = 0;
    while (st < raw.size()) {
        size_t e = raw.find(L"\r\n", st);
        if (e == std::wstring::npos) e = raw.find(L'\n', st);
        std::wstring line = (e == std::wstring::npos) ? raw.substr(st) : raw.substr(st, e - st);
        st = (e == std::wstring::npos) ? raw.size() : (raw[e] == L'\r' ? e + 2 : e + 1);
        size_t colon = line.find(L':');
        if (colon != std::wstring::npos) {
            std::wstring k = ToLower(TrimHeader(line.substr(0, colon)));
            if (IsForbiddenResponseHeaderName(k)) continue;
            filtered += line + L"\r\n";
        }
    }
    return Value::S(filtered);
}

NATIVE(XHR_getResponseHeader) {
    UNUSED;
    std::wstring name = ToLower(TrimHeader(rt.ToStr(A(0))));
    if (IsForbiddenResponseHeaderName(name)) return Value::Null_();
    std::wstring raw = rt.ToStr(rt.Get(thisV, L"\x02rawHeaders"));
    size_t st = 0;
    while (st < raw.size()) {
        size_t e = raw.find(L"\r\n", st);
        if (e == std::wstring::npos) e = raw.find(L'\n', st);
        std::wstring line = (e == std::wstring::npos) ? raw.substr(st) : raw.substr(st, e - st);
        st = (e == std::wstring::npos) ? raw.size() : (raw[e] == L'\r' ? e + 2 : e + 1);
        size_t colon = line.find(L':');
        if (colon != std::wstring::npos) {
            std::wstring k = ToLower(TrimHeader(line.substr(0, colon)));
            if (k == name) {
                return Value::S(TrimHeader(line.substr(colon + 1)));
            }
        }
    }
    return Value::Null_();
}

NATIVE(XHR_overrideMimeType) {
    UNUSED;
    return Value();
}

NATIVE(Illegal_ctor) { UNUSED; rt.Throw(L"TypeError", L"Illegal constructor"); }
NATIVE(Image_ctor) {
    UNUSED;
    Node* n = NewNode(Doc(rt), Node::Elem, L"img");
    if (!A(0).IsUndef()) SetAttr(rt, n, L"width", rt.ToStr(A(0)));
    if (!A(1).IsUndef()) SetAttr(rt, n, L"height", rt.ToStr(A(1)));
    return W(rt, n);
}
NATIVE(AbortCtl_ctor) {
    UNUSED;
    Obj* o = rt.NewObject();
    Obj* sig = rt.NewObject();
    rt.DefineData(sig, L"aborted", Value::B(false));
    for (const wchar_t* k : {L"addEventListener", L"removeEventListener"}) rt.DefineMethod(sig, k, Win_noop, 2);
    rt.DefineData(o, L"signal", Value::O(sig));
    rt.DefineMethod(o, L"abort", [](Runtime& r, Obj*, const Value& t, std::vector<Value>&) { r.Put(r.Get(t, L"signal"), L"aborted", Value::B(true)); return Value(); }, 0);
    return Value::O(o);
}
NATIVE(Nav_sendBeacon) { UNUSED; return Value::B(false); }

static void FillSecureRandomBytes(uint8_t* dst, size_t len) {
    if (!dst || len == 0) return;
#ifdef _WIN32
    if (BCryptGenRandom(nullptr, dst, static_cast<ULONG>(len), BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0) {
        return;
    }
#endif
    std::random_device rd;
    for (size_t i = 0; i < len; i++) {
        dst[i] = static_cast<uint8_t>(rd() & 0xFF);
    }
}

NATIVE(Crypto_randomUUID) {
    UNUSED;
    uint64_t r1 = 0, r2 = 0;
    uint8_t bytes[16];
    FillSecureRandomBytes(bytes, sizeof(bytes));
    std::memcpy(&r1, bytes, 8);
    std::memcpy(&r2, bytes + 8, 8);
    r1 = (r1 & 0xFFFFFFFFFFFF0FFFULL) | 0x0000000000004000ULL;
    r2 = (r2 & 0x3FFFFFFFFFFFFFFFULL) | 0x8000000000000000ULL;
    wchar_t buf[64];
    swprintf_s(buf, L"%08x-%04x-%04x-%02x%02x-%012llx",
               uint32_t(r1 >> 32),
               uint16_t(r1 >> 16),
               uint16_t(r1),
               uint8_t(r2 >> 56),
               uint8_t(r2 >> 48),
               r2 & 0xFFFFFFFFFFFFULL);
    return Value::S(std::wstring(buf));
}

NATIVE(Crypto_getRandomValues) {
    UNUSED;
    Value arr = A(0);
    if (!arr.IsObj() || arr.o->cls != Cls::TypedArray || !arr.o->x || !arr.o->x->bufferData) {
        rt.Throw(L"TypeMismatchError", L"getRandomValues requires a TypedArray");
    }
    size_t byteLen = arr.o->x->byteLength;
    size_t byteOff = arr.o->x->byteOffset;
    size_t bufSz = arr.o->x->bufferData->size();
    if (byteLen > 65536) rt.Throw(L"QuotaExceededError", L"The requested length exceeds 65,536 bytes");
    if (byteOff > bufSz || byteLen > bufSz - byteOff) {
        rt.Throw(L"RangeError", L"TypedArray view out of bounds");
    }
    if (byteLen > 0) {
        FillSecureRandomBytes(arr.o->x->bufferData->data() + byteOff, byteLen);
    }
    return arr;
}

NATIVE(Clip_writeText) {
    UNUSED;
    std::wstring text = rt.ToStr(A(0));
    if (text.size() > 1024 * 1024) text.resize(1024 * 1024);
    rt.DefineData(rt.global, L"\x02clip", Value::S(std::move(text)), false);
    Obj* p = rt.NewPromise();
    rt.ResolvePromise(p, Value());
    return Value::O(p);
}

NATIVE(Clip_readText) {
    UNUSED;
    Value v = rt.Get(Value::O(rt.global), L"\x02clip");
    std::wstring text = v.IsStr() ? *v.s : L"";
    Obj* p = rt.NewPromise();
    rt.ResolvePromise(p, Value::S(std::move(text)));
    return Value::O(p);
}

Obj* NativeCtor(Runtime& rt, const wchar_t* name, NativeFn fn, Obj* proto) {
    Obj* c = rt.NewFunction(fn, name, 0, true);
    if (proto) {
        Prop& p = c->props.Put(L"prototype");
        p.v = Value::O(proto);
        p.enumerable = false;
        if (!proto->props.Find(L"constructor")) rt.DefineData(proto, L"constructor", Value::O(c), false);
    }
    rt.DefineData(rt.global, name, Value::O(c), false);
    rt.ctors[name] = c;
    return c;
}

// Olay dagitimi: hedeften yukari dogru, sonra window
bool Dispatch(Runtime& rt, Node* target, Obj* ev) {
    std::wstring type = rt.ToStr(rt.Get(Value::O(ev), L"type"));
    bool bubbles = rt.Truthy(rt.Get(Value::O(ev), L"bubbles"));
    rt.Put(Value::O(ev), L"target", W(rt, target));
    // composed olaylar (kullanici olaylari ve composed:true) shadow root'tan host'a gecer;
    // shadow disindaki dinleyiciler hedefi host olarak gorur (retargeting).
    bool composed = rt.Truthy(rt.Get(Value::O(ev), L"composed")) || rt.Truthy(rt.Get(Value::O(ev), L"isTrusted"));
    std::vector<Node*> path, targets;
    Node* tgt = target;
    for (Node* p = target; p && path.size() < 1000;) {
        path.push_back(p);
        targets.push_back(tgt);
        if (p->parent) p = p->parent;
        else if (p->kind == Node::Shadow && p->host && composed) { p = p->host; tgt = p; }
        else p = nullptr;
    }
    {
        std::vector<Value> pv;
        for (Node* x : path) if (x->kind != Node::Shadow || x->shadowMode == 1) pv.push_back(W(rt, x));
        if (bubbles || path.empty() || path.back()->kind == Node::Doc) pv.push_back(Value::O(rt.global));
        rt.DefineData(ev, L"\x02path", Value::O(rt.NewArrayFrom(pv)), false);
    }
    auto fire = [&](Obj* host, const Value& thisObj) -> bool {
        rt.Put(Value::O(ev), L"currentTarget", thisObj);
        // on<olay> ozelligi
        Value prop = rt.Get(thisObj, L"on" + type);
        if (!IsCallable(prop) && host->x && host->x->node && host->x->node->kind == Node::Elem) {
            if (auto* code = host->x->node->Attr((L"on" + type).c_str())) {
                // satir ici olay isleyici: bir kez derlenir
                prop = rt.EvalGlobal(L"(function(event){\n" + *code + L"\n})", L"on" + type);
                rt.DefineData(host, L"on" + type, prop, false);
            }
        }
        if (IsCallable(prop)) {
            std::vector<Value> a{Value::O(ev)};
            Value r = rt.Call(prop, thisObj, a);
            if (r.t == Value::Bool && !r.b) ev->x->defaultPrevented = true;
        }
        if (host->x) {
            auto ls = host->x->listeners;
            for (auto& l : ls) {
                if (l.type != type) continue;
                if (l.once) {
                    auto& real = host->x->listeners;
                    for (size_t i = 0; i < real.size(); i++) if (real[i].type == l.type && rt.StrictEq(real[i].fn, l.fn)) { real.erase(real.begin() + long(i)); break; }
                }
                std::vector<Value> a{Value::O(ev)};
                try {
                    if (IsCallable(l.fn)) rt.Call(l.fn, thisObj, a);
                    else if (l.fn.IsObj()) rt.Call(rt.Get(l.fn, L"handleEvent"), l.fn, a);
                } catch (JSThrow& t) {
                    rt.Report(L"olay: " + type, t);
                }
            }
        }
        return !ev->x->stopProp;
    };
    for (size_t i = 0; i < path.size(); i++) {
        Obj* w = rt.WrapNode(path[i]);
        if (i == 0 || targets[i] != targets[i - 1]) rt.Put(Value::O(ev), L"target", W(rt, targets[i]));
        rt.Put(Value::O(ev), L"eventPhase", Value::N(i == 0 ? 2 : 3));
        if (!fire(w, Value::O(w))) return !ev->x->defaultPrevented;
        if (!bubbles) return !ev->x->defaultPrevented;
    }
    if (bubbles || path.empty() || path.back()->kind == Node::Doc) fire(rt.global, Value::O(rt.global));
    return !ev->x->defaultPrevented;
}

// ======================================================================
//  Custom Elements + Shadow DOM
// ======================================================================

bool IsConnectedNode(Runtime& rt, const Node* n) { return rt.doc && Contains(rt.doc->root.get(), n); }

// Shadow dahil agac sirasi: oge, kendi shadow agaci, sonra light cocuklari
template <class F>
void ForEachComposed(Node* root, F f) {
    std::vector<Node*> st{root};
    size_t guard = 0;
    while (!st.empty() && guard++ < size_t(kMaxNodes)) {
        Node* c = st.back();
        st.pop_back();
        if (c->kind == Node::Elem) f(c);
        for (size_t i = c->kids.size(); i-- > 0;) st.push_back(c->kids[i].get());
        if (c->shadow) st.push_back(c->shadow.get());
    }
}

int CEDefFor(Runtime& rt, const std::wstring& name) {
    auto it = rt.ceByName.find(name);
    if (it == rt.ceByName.end() || rt.ceDefs[size_t(it->second)].extends) return -1;
    return it->second;
}

bool CEObserves(Runtime& rt, Node* n, const std::wstring& name) {
    if (n->ceState != 1 || n->ceDef < 0 || size_t(n->ceDef) >= rt.ceDefs.size()) return false;
    const CEDef& d = rt.ceDefs[size_t(n->ceDef)];
    if (!IsCallable(d.attrChanged)) return false;
    for (auto& o : d.observed) if (o == name) return true;
    return false;
}

void CEAttr(Runtime& rt, Node* n, const std::wstring& name, const Value& oldV, const Value& newV) {
    if (!CEObserves(rt, n, name)) return;
    CEReaction r;
    r.kind = 3;
    r.node = n;
    r.name = name;
    r.oldV = oldV;
    r.newV = newV;
    rt.ceQueue.push_back(r);
}

void CEEnqueue(Runtime& rt, uint8_t kind, Node* n) {
    if (rt.ceQueue.size() > 2000000) throw JSAbort{L"özel öge tepki kuyruğu taştı"};
    CEReaction r;
    r.kind = kind;
    r.node = n;
    rt.ceQueue.push_back(r);
}

// Geri cagirmayi calistir (hatalar raporlanir, yayilmaz)
void CEInvoke(Runtime& rt, Node* e, uint8_t kind, const std::wstring& name, const Value& oldV, const Value& newV) {
    if (e->ceState != 1 || e->ceDef < 0 || size_t(e->ceDef) >= rt.ceDefs.size()) return;
    const CEDef& d = rt.ceDefs[size_t(e->ceDef)];
    Value fn = kind == 1 ? d.connected : kind == 2 ? d.disconnected : d.attrChanged;
    if (!IsCallable(fn)) return;
    if (kind == 1 && !IsConnectedNode(rt, e)) return;
    std::vector<Value> a;
    if (kind == 3) a = {Value::S(name), oldV, newV, Value::Null_()};
    try {
        rt.Call(fn, W(rt, e), a);
    } catch (JSThrow& t) {
        rt.Report(L"customElements: " + e->name, t);
    }
}

// Elemani tanima gore yukselt: prototipi degistir, kurucuyu calistir, sonra
// gozlenen ozniteliklerle attributeChangedCallback ve bagliysa connectedCallback.
void CEUpgrade(Runtime& rt, Node* e, int di) {
    if (e->ceState != 0 || di < 0 || size_t(di) >= rt.ceDefs.size()) return;
    Obj* ctor = rt.ceDefs[size_t(di)].ctor;
    Obj* proto = rt.ceDefs[size_t(di)].proto;
    std::wstring name = rt.ceDefs[size_t(di)].name;
    Obj* w = rt.WrapNode(e);
    Obj* oldProto = w->proto;
    w->proto = proto;
    e->ceDef = int16_t(di);
    rt.ceConstruct.emplace_back(di, e);
    bool ok = true;
    try {
        std::vector<Value> none;
        Value r = rt.Construct(Value::O(ctor), none, ctor);
        if (!r.IsObj() || r.o != w) {
            ok = false;
            JSThrow t{Value::O(rt.NewError(L"TypeError", L"Custom element constructor for '" + name + L"' did not return the element (super() eksik?)"))};
            rt.Report(L"customElements", t);
        }
    } catch (JSThrow& t) {
        ok = false;
        rt.Report(L"customElements: " + name, t);
    } catch (...) {
        rt.ceConstruct.pop_back();
        throw;
    }
    rt.ceConstruct.pop_back();
    Dirty(rt);
    if (!ok) {
        e->ceState = 2;
        e->ceDef = -1;
        w->proto = oldProto;
        return;
    }
    e->ceState = 1;
    auto attrs = e->attrs;
    for (auto& a : attrs)
        if (CEObserves(rt, e, a.first)) CEInvoke(rt, e, 3, a.first, Value::Null_(), Value::S(a.second));
    if (IsConnectedNode(rt, e)) {
        e->ceConnected = true;
        CEInvoke(rt, e, 1, L"", Value(), Value());
    }
}

void CEInserted(Runtime& rt, Node* n, bool upgradeDisconnected) {
    if (rt.ceDefs.empty()) return;
    bool conn = IsConnectedNode(rt, n);
    ForEachComposed(n, [&](Node* e) {
        if (e->ceState == 1) {
            if (conn && !e->ceConnected) { e->ceConnected = true; CEEnqueue(rt, 1, e); }
        } else if (e->ceState == 0 && (conn || upgradeDisconnected) && e->name.find(L'-') != std::wstring::npos) {
            if (CEDefFor(rt, e->name) >= 0) CEEnqueue(rt, 0, e);
        }
    });
}

void CERemoved(Runtime& rt, Node* n) {
    if (rt.ceDefs.empty() || IsConnectedNode(rt, n)) return;
    ForEachComposed(n, [&](Node* e) {
        if (e->ceState == 1 && e->ceConnected) { e->ceConnected = false; CEEnqueue(rt, 2, e); }
    });
}

// ---- slotchange (mikro gorevde, slot basina bir kez) ----
Value SlotChangeJob(Runtime& rt, Obj*, const Value&, std::vector<Value>&) {
    std::vector<Node*> list;
    list.swap(rt.slotChangePending);
    for (Node* s : list) {
        if (!IsConnectedNode(rt, s)) continue;
        Obj* ev = MakeEvent(rt, L"slotchange", true, false);
        rt.Put(Value::O(ev), L"isTrusted", Value::B(false));
        Dispatch(rt, s, ev);
    }
    return Value();
}

void SlotChangeFor(Runtime& rt, Node* lightChild) {
    if (!lightChild || !lightChild->parent || !lightChild->parent->shadow) return;
    Node* slot = const_cast<Node*>(AssignedSlot(lightChild));
    if (!slot) return;
    for (Node* p : rt.slotChangePending) if (p == slot) return;
    rt.slotChangePending.push_back(slot);
    if (rt.slotChangePending.size() == 1) rt.Enqueue(Value::O(rt.NewFunction(SlotChangeJob, L"", 0)), {});
}

// ---- HTMLElement kurucusu: class X extends HTMLElement ----

// Etikete ozgu prototipler: HTMLAnchorElement.prototype -> HTMLElement.prototype (= Element.prototype) ...
// Boylece `el instanceof HTMLInputElement` yalnizca <input> icin dogru olur.
static void InstallTagProtos(Runtime& rt, Obj* EP) {
    struct T { const wchar_t* ctor; const wchar_t* parent; std::vector<const wchar_t*> tags; };
    const std::vector<T> table = {
        {L"HTMLMediaElement", nullptr, {}},
        {L"HTMLVideoElement", L"HTMLMediaElement", {L"video"}},
        {L"HTMLAudioElement", L"HTMLMediaElement", {L"audio"}},
        {L"HTMLDivElement", nullptr, {L"div"}}, {L"HTMLSpanElement", nullptr, {L"span"}},
        {L"HTMLParagraphElement", nullptr, {L"p"}}, {L"HTMLAnchorElement", nullptr, {L"a"}},
        {L"HTMLAreaElement", nullptr, {L"area"}}, {L"HTMLImageElement", nullptr, {L"img"}},
        {L"HTMLPictureElement", nullptr, {L"picture"}}, {L"HTMLSourceElement", nullptr, {L"source"}},
        {L"HTMLTrackElement", nullptr, {L"track"}}, {L"HTMLFormElement", nullptr, {L"form"}},
        {L"HTMLInputElement", nullptr, {L"input"}}, {L"HTMLButtonElement", nullptr, {L"button"}},
        {L"HTMLSelectElement", nullptr, {L"select"}}, {L"HTMLOptionElement", nullptr, {L"option"}},
        {L"HTMLOptGroupElement", nullptr, {L"optgroup"}}, {L"HTMLTextAreaElement", nullptr, {L"textarea"}},
        {L"HTMLLabelElement", nullptr, {L"label"}}, {L"HTMLFieldSetElement", nullptr, {L"fieldset"}},
        {L"HTMLLegendElement", nullptr, {L"legend"}}, {L"HTMLOutputElement", nullptr, {L"output"}},
        {L"HTMLProgressElement", nullptr, {L"progress"}}, {L"HTMLMeterElement", nullptr, {L"meter"}},
        {L"HTMLDataListElement", nullptr, {L"datalist"}}, {L"HTMLScriptElement", nullptr, {L"script"}},
        {L"HTMLIFrameElement", nullptr, {L"iframe"}}, {L"HTMLEmbedElement", nullptr, {L"embed"}},
        {L"HTMLObjectElement", nullptr, {L"object"}}, {L"HTMLCanvasElement", nullptr, {L"canvas"}},
        {L"HTMLTemplateElement", nullptr, {L"template"}}, {L"HTMLSlotElement", nullptr, {L"slot"}},
        {L"HTMLBodyElement", nullptr, {L"body"}}, {L"HTMLHeadElement", nullptr, {L"head"}},
        {L"HTMLHtmlElement", nullptr, {L"html"}}, {L"HTMLTitleElement", nullptr, {L"title"}},
        {L"HTMLMetaElement", nullptr, {L"meta"}}, {L"HTMLBaseElement", nullptr, {L"base"}},
        {L"HTMLLinkElement", nullptr, {L"link"}}, {L"HTMLStyleElement", nullptr, {L"style"}},
        {L"HTMLHeadingElement", nullptr, {L"h1", L"h2", L"h3", L"h4", L"h5", L"h6"}},
        {L"HTMLUListElement", nullptr, {L"ul"}}, {L"HTMLOListElement", nullptr, {L"ol"}},
        {L"HTMLLIElement", nullptr, {L"li"}}, {L"HTMLDListElement", nullptr, {L"dl"}},
        {L"HTMLTableElement", nullptr, {L"table"}}, {L"HTMLTableCaptionElement", nullptr, {L"caption"}},
        {L"HTMLTableSectionElement", nullptr, {L"thead", L"tbody", L"tfoot"}},
        {L"HTMLTableRowElement", nullptr, {L"tr"}}, {L"HTMLTableCellElement", nullptr, {L"td", L"th"}},
        {L"HTMLTableColElement", nullptr, {L"col", L"colgroup"}},
        {L"HTMLBRElement", nullptr, {L"br"}}, {L"HTMLHRElement", nullptr, {L"hr"}},
        {L"HTMLPreElement", nullptr, {L"pre", L"listing", L"xmp"}}, {L"HTMLQuoteElement", nullptr, {L"blockquote", L"q"}},
        {L"HTMLModElement", nullptr, {L"ins", L"del"}}, {L"HTMLTimeElement", nullptr, {L"time"}},
        {L"HTMLDataElement", nullptr, {L"data"}}, {L"HTMLDialogElement", nullptr, {L"dialog"}},
        {L"HTMLDetailsElement", nullptr, {L"details"}}, {L"HTMLMenuElement", nullptr, {L"menu"}},
        {L"HTMLMapElement", nullptr, {L"map"}}, {L"HTMLUnknownElement", nullptr, {}},
        {L"SVGElement", nullptr, {}},
        {L"SVGGraphicsElement", L"SVGElement", {L"g", L"defs", L"use", L"switch", L"foreignobject", L"image"}},
        {L"SVGSVGElement", L"SVGGraphicsElement", {L"svg"}},
        {L"SVGGeometryElement", L"SVGGraphicsElement", {}},
        {L"SVGPathElement", L"SVGGeometryElement", {L"path"}}, {L"SVGCircleElement", L"SVGGeometryElement", {L"circle"}},
        {L"SVGRectElement", L"SVGGeometryElement", {L"rect"}}, {L"SVGEllipseElement", L"SVGGeometryElement", {L"ellipse"}},
        {L"SVGLineElement", L"SVGGeometryElement", {L"line"}}, {L"SVGPolylineElement", L"SVGGeometryElement", {L"polyline"}},
        {L"SVGPolygonElement", L"SVGGeometryElement", {L"polygon"}},
        {L"SVGTextContentElement", L"SVGGraphicsElement", {}},
        {L"SVGTextElement", L"SVGTextContentElement", {L"text"}}, {L"SVGTSpanElement", L"SVGTextContentElement", {L"tspan", L"textpath"}},
        {L"SVGSymbolElement", L"SVGElement", {L"symbol"}}, {L"SVGStopElement", L"SVGElement", {L"stop"}},
        {L"SVGGradientElement", L"SVGElement", {}},
        {L"SVGLinearGradientElement", L"SVGGradientElement", {L"lineargradient"}},
        {L"SVGRadialGradientElement", L"SVGGradientElement", {L"radialgradient"}},
        {L"SVGClipPathElement", L"SVGElement", {L"clippath"}}, {L"SVGMaskElement", L"SVGElement", {L"mask"}},
        {L"SVGPatternElement", L"SVGElement", {L"pattern"}}, {L"SVGFilterElement", L"SVGElement", {L"filter"}},
        {L"SVGMarkerElement", L"SVGElement", {L"marker"}},
    };
    std::unordered_map<std::wstring, Obj*> byName;
    for (auto& t : table) {
        Obj* parent = t.parent ? byName[t.parent] : EP;
        Obj* proto = rt.NewObject(parent ? parent : EP);
        Obj* c = NativeCtor(rt, t.ctor, Illegal_ctor, proto);
        if (t.parent && byName.count(t.parent)) c->proto = rt.ctors[t.parent];
        else c->proto = rt.ctors.count(L"HTMLElement") ? rt.ctors[L"HTMLElement"] : c->proto;
        byName[t.ctor] = proto;
        for (auto* tag : t.tags) rt.tagProtos[tag] = proto;
    }
}
NATIVE(HTMLElement_ctor) {
    UNUSED;
    Obj* nt = rt.nativeNewTarget;
    if (!nt) rt.Throw(L"TypeError", L"Illegal constructor");
    int di = -1;
    for (size_t i = 0; i < rt.ceDefs.size(); i++) if (rt.ceDefs[i].ctor == nt) { di = int(i); break; }
    if (di < 0) rt.Throw(L"TypeError", L"Illegal constructor: bu sınıf customElements.define ile tanımlanmamış");
    // Yukseltme: kurulmakta olan mevcut ogeyi dondur
    if (!rt.ceConstruct.empty() && rt.ceConstruct.back().first == di && rt.ceConstruct.back().second) {
        Node* e = rt.ceConstruct.back().second;
        rt.ceConstruct.back().second = nullptr;
        return Value::O(rt.WrapNode(e));
    }
    // Dogrudan: new X()
    Node* e = NewNode(Doc(rt), Node::Elem, rt.ceDefs[size_t(di)].name);
    Obj* w = rt.WrapNode(e);
    Value pr = rt.Get(Value::O(nt), L"prototype");
    w->proto = pr.IsObj() ? pr.o : rt.ceDefs[size_t(di)].proto;
    e->ceState = 1;
    e->ceDef = int16_t(di);
    return Value::O(w);
}

bool ValidCEName(const std::wstring& n) {
    if (n.size() < 2 || n[0] < L'a' || n[0] > L'z' || n.find(L'-') == std::wstring::npos) return false;
    for (wchar_t c : n) {
        if (c >= L'A' && c <= L'Z') return false;
        if (c < 0x80 && !((c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9') || c == L'-' || c == L'.' || c == L'_')) return false;
    }
    for (const wchar_t* r : {L"annotation-xml", L"color-profile", L"font-face", L"font-face-src", L"font-face-uri",
                             L"font-face-format", L"font-face-name", L"missing-glyph"})
        if (n == r) return false;
    return true;
}

NATIVE(CE_define) {
    UNUSED;
    std::wstring name = rt.ToStr(A(0));
    if (!ValidCEName(name)) rt.Throw(L"SyntaxError", L"Failed to execute 'define' on 'CustomElementRegistry': \"" + name + L"\" is not a valid custom element name");
    if (rt.ceByName.count(name)) rt.Throw(L"Error", L"NotSupportedError: the name \"" + name + L"\" has already been used with this registry");
    if (!IsCallable(A(1))) rt.Throw(L"TypeError", L"Failed to execute 'define' on 'CustomElementRegistry': The provided value is not a constructor.");
    Obj* ctor = A(1).o;
    for (auto& d : rt.ceDefs) if (d.ctor == ctor) rt.Throw(L"Error", L"NotSupportedError: this constructor has already been used with this registry");
    Value pr = rt.Get(A(1), L"prototype");
    if (!pr.IsObj()) rt.Throw(L"TypeError", L"The 'prototype' property of the constructor is not an object");
    CEDef d;
    d.name = name;
    d.ctor = ctor;
    d.proto = pr.o;
    d.connected = rt.Get(pr, L"connectedCallback");
    d.disconnected = rt.Get(pr, L"disconnectedCallback");
    d.adopted = rt.Get(pr, L"adoptedCallback");
    d.attrChanged = rt.Get(pr, L"attributeChangedCallback");
    if (IsCallable(d.attrChanged)) {
        Value obs = rt.Get(A(1), L"observedAttributes");
        if (!obs.IsNullish()) for (auto& v : rt.IterateToList(obs, 10000)) d.observed.push_back(ToLower(rt.ToStr(v)));
    }
    if (A(2).IsObj()) {
        Value ex = rt.Get(A(2), L"extends");
        if (!ex.IsNullish()) d.extends = true;
    }
    int di = int(rt.ceDefs.size());
    rt.ceDefs.push_back(d);
    rt.ceByName[name] = di;
    // Belgede zaten bulunan ogeleri (shadow agaclari dahil, belge sirasiyla) yukselt
    if (rt.doc && !d.extends) {
        ForEachComposed(rt.doc->root.get(), [&](Node* e) {
            if (e->ceState == 0 && e->name == name) CEEnqueue(rt, 0, e);
        });
    }
    auto it = rt.ceWhenDefined.find(name);
    if (it != rt.ceWhenDefined.end()) {
        Obj* p = it->second;
        rt.ceWhenDefined.erase(it);
        rt.ResolvePromise(p, Value::O(ctor));
    }
    return Value();
}

NATIVE(CE_get) {
    UNUSED;
    auto it = rt.ceByName.find(rt.ToStr(A(0)));
    return it == rt.ceByName.end() ? Value() : Value::O(rt.ceDefs[size_t(it->second)].ctor);
}

NATIVE(CE_getName) {
    UNUSED;
    for (auto& d : rt.ceDefs) if (A(0).IsObj() && d.ctor == A(0).o) return Value::S(d.name);
    return Value::Null_();
}

NATIVE(CE_whenDefined) {
    UNUSED;
    std::wstring name = rt.ToStr(A(0));
    Obj* p;
    auto it = rt.ceByName.find(name);
    if (it != rt.ceByName.end()) {
        p = rt.NewPromise();
        rt.ResolvePromise(p, Value::O(rt.ceDefs[size_t(it->second)].ctor));
        return Value::O(p);
    }
    if (!ValidCEName(name)) {
        p = rt.NewPromise();
        rt.RejectPromise(p, Value::O(rt.NewError(L"SyntaxError", L"\"" + name + L"\" is not a valid custom element name")));
        return Value::O(p);
    }
    auto w = rt.ceWhenDefined.find(name);
    if (w != rt.ceWhenDefined.end()) return Value::O(w->second);
    p = rt.NewPromise();
    rt.ceWhenDefined[name] = p;
    return Value::O(p);
}

NATIVE(CE_upgrade) {
    UNUSED;
    Node* root = NOpt(A(0));
    if (!root) return Value();
    std::vector<Node*> list;
    ForEachComposed(root, [&](Node* e) { if (e->ceState == 0) list.push_back(e); });
    for (Node* e : list) { int di = CEDefFor(rt, e->name); if (di >= 0) CEUpgrade(rt, e, di); }
    return Value();
}

// ---- Shadow DOM API ----
NATIVE(El_attachShadow) {
    UNUSED;
    Node* h = N(rt, thisV);
    if (h->kind != Node::Elem) rt.Throw(L"Error", L"NotSupportedError: This element does not support attachShadow");
    if (h->shadow) rt.Throw(L"Error", L"NotSupportedError: Failed to execute 'attachShadow' on 'Element': Shadow root cannot be created on a host which already hosts a shadow tree.");
    std::wstring mode = L"open";
    if (A(0).IsObj()) { Value m = rt.Get(A(0), L"mode"); if (!m.IsUndef()) mode = rt.ToStr(m); }
    if (mode != L"open" && mode != L"closed") rt.Throw(L"TypeError", L"Failed to execute 'attachShadow' on 'Element': The provided value '" + mode + L"' is not a valid enum value of type ShadowRootMode.");
    Node* s = AttachShadowRoot(Doc(rt), h, mode == L"closed" ? 2 : 1);
    Dirty(rt);
    return W(rt, s);
}
NATIVE(El_shadowRoot) {
    UNUSED;
    Node* h = N(rt, thisV);
    return (h->shadow && h->shadow->shadowMode == 1) ? W(rt, h->shadow.get()) : Value::Null_();
}
NATIVE(SR_host) { UNUSED; Node* s = N(rt, thisV); return s->kind == Node::Shadow ? W(rt, s->host) : Value::Null_(); }
NATIVE(SR_mode) { UNUSED; Node* s = N(rt, thisV); return Value::S(s->shadowMode == 2 ? L"closed" : L"open"); }
NATIVE(SR_null) { UNUSED; return Value::Null_(); }
NATIVE(SR_false) { UNUSED; return Value::B(false); }
NATIVE(SR_named) { UNUSED; return Value::S(L"named"); }
NATIVE(SR_getElementById) {
    UNUSED;
    Node* s = N(rt, thisV);
    std::wstring id = rt.ToStr(A(0));
    Node* found = nullptr;
    ForEachElem(s, false, [&](Node* e) { if (e->idAttr == id) { found = e; return false; } return true; });
    return W(rt, found);
}

NATIVE(El_assignedSlot) {
    UNUSED;
    Node* n = N(rt, thisV);
    const Node* s = AssignedSlot(n);
    // kapali shadow root'taki slot disariya gosterilmez
    if (s) { const Node* r = ShadowRootOf(s); if (r && r->shadowMode == 2) s = nullptr; }
    return W(rt, const_cast<Node*>(s));
}
NATIVE(El_slot) { UNUSED; auto* v = N(rt, thisV)->Attr(L"slot"); return Value::S(v ? *v : L""); }
NATIVE(El_setSlot) { UNUSED; Node* n = N(rt, thisV); SetAttr(rt, n, L"slot", rt.ToStr(A(0))); SlotChangeFor(rt, n); Dirty(rt); return Value(); }

void FlattenAssigned(const Node* slot, bool flatten, std::vector<const Node*>& out, int depth) {
    std::vector<const Node*> v;
    AssignedNodes(slot, v);
    if (v.empty() && flatten) for (auto& k : slot->kids) v.push_back(k.get());
    for (const Node* x : v) {
        if (flatten && depth < 16 && x->kind == Node::Elem && x->name == L"slot" && ShadowRootOf(x)) FlattenAssigned(x, true, out, depth + 1);
        else out.push_back(x);
    }
}
Value AssignedImpl(Runtime& rt, const Value& thisV, std::vector<Value>& args, bool elemsOnly) {
    Node* n = N(rt, thisV);
    std::vector<Value> r;
    if (n->name == L"slot") {
        bool flatten = A(0).IsObj() && rt.Truthy(rt.Get(A(0), L"flatten"));
        std::vector<const Node*> v;
        FlattenAssigned(n, flatten, v, 0);
        for (const Node* x : v) if (!elemsOnly || x->kind == Node::Elem) r.push_back(W(rt, const_cast<Node*>(x)));
    }
    return Value::O(rt.NewArrayFrom(r));
}
NATIVE(El_assignedNodes) { UNUSED; return AssignedImpl(rt, thisV, args, false); }
NATIVE(El_assignedElements) { UNUSED; return AssignedImpl(rt, thisV, args, true); }

// <template>.content: sablon cocuklari bir belge parcasina tasinir
NATIVE(El_templateContent) {
    UNUSED;
    Node* n = N(rt, thisV);
    if (n->name != L"template") return Value();
    Node*& frag = rt.templateContent[n];
    if (!frag) { frag = NewNode(Doc(rt), Node::Elem, L"#fragment"); rt.templateFragments[frag] = true; }
    if (!n->kids.empty()) {
        for (auto& k : TemplateNodes(n, Doc(rt))) { k->parent = frag; frag->kids.push_back(std::move(k)); }
        Dirty(rt);
    }
    return W(rt, frag);
}

// ---- Kurulabilir stil sayfasi (CSSStyleSheet) ----
// Not: adoptedStyleSheets bilerek sunulmaz; kutuphaneler (Lit vb.) shadow root'a <style> ekler.
NATIVE(CSS_ctor) {
    UNUSED;
    Obj* o = rt.NewObject(rt.nativeNewTarget ? rt.Get(Value::O(rt.nativeNewTarget), L"prototype").o : nullptr);
    rt.DefineData(o, L"\x02css", Value::S(L""), false);
    rt.DefineData(o, L"cssRules", Value::O(rt.NewArray(0)));
    rt.DefineData(o, L"disabled", Value::B(false));
    return Value::O(o);
}
void CssSetText(Runtime& rt, const Value& self, const std::wstring& t) {
    rt.Put(self, L"\x02css", Value::S(t));
    std::vector<Value> rules;
    StyleSheet tmp;
    tmp.Add(t);
    for (auto& r : tmp.rules) {
        Obj* ro = rt.NewObject();
        std::wstring decl;
        for (auto& d : *r.decls) decl += d.prop + L": " + d.value + (d.important ? L" !important" : L"") + L"; ";
        rt.DefineData(ro, L"cssText", Value::S(decl));
        rules.push_back(Value::O(ro));
    }
    rt.Put(self, L"cssRules", Value::O(rt.NewArrayFrom(rules)));
}
NATIVE(CSS_replaceSync) { UNUSED; CssSetText(rt, thisV, rt.ToStr(A(0))); return Value(); }
NATIVE(CSS_replace) { UNUSED; CssSetText(rt, thisV, rt.ToStr(A(0))); Obj* p = rt.NewPromise(); rt.ResolvePromise(p, thisV); return Value::O(p); }
NATIVE(CSS_insertRule) {
    UNUSED;
    std::wstring cur = rt.ToStr(rt.Get(thisV, L"\x02css"));
    CssSetText(rt, thisV, cur + L"\n" + rt.ToStr(A(0)));
    return Value::N(0);
}
NATIVE(CSS_text) { UNUSED; return rt.Get(thisV, L"\x02css"); }
// \x02cssom(styleOgesi, islem, ...): CSSOM (insertRule/deleteRule) sonucu cizilecek kurallar
//   'init', dizi | 'ins', i, metin | 'del', i | 'set', i, metin | 'reset'
NATIVE(Win_cssom) {
    UNUSED;
    if (!A(0).IsObj()) return Value();
    Node* n = N(rt, A(0));
    std::wstring op = rt.ToStr(A(1));
    if (op == L"reset") { n->cssom.reset(); rt.dirty = true; return Value(); }
    if (op == L"init") {
        auto v = std::make_shared<std::vector<std::wstring>>();
        if (A(2).IsObj()) {
            double len = rt.ToNum(rt.Get(A(2), L"length"));
            for (double i = 0; i < len && i < 200000; i++) v->push_back(rt.ToStr(rt.Get(A(2), rt.ToStr(Value::N(i)))));
        }
        n->cssom = v;
        rt.dirty = true;
        return Value();
    }
    if (!n->cssom) n->cssom = std::make_shared<std::vector<std::wstring>>();
    auto& v = *n->cssom;
    double di = rt.ToNum(A(2));
    if (!(di >= 0)) return Value();
    size_t i = size_t(di);
    if (op == L"ins" && i <= v.size() && v.size() < 200000) v.insert(v.begin() + long(i), rt.ToStr(A(3)));
    else if (op == L"del" && i < v.size()) v.erase(v.begin() + long(i));
    else if (op == L"set" && i < v.size()) v[i] = rt.ToStr(A(3));
    rt.dirty = true;
    return Value();
}

// ---- <canvas> 2D baglami (cizim yok; renk ayristirma ve ozellik algilama icin) ----
// Kutuphaneler 1x1 tuvali renk normallestirmek icin kullanir: fillStyle -> fillRect -> getImageData.
NATIVE(Ctx_fillRect) {
    UNUSED;
    uint32_t c = 0;
    Value fs = rt.Get(thisV, L"fillStyle");
    if (!fs.IsStr() || !ParseColor(ToLower(Trim(*fs.s)), c)) c = 0xFF000000;
    rt.Put(thisV, L"\x02px", Value::N(double(c)));
    return Value();
}
NATIVE(Ctx_clearRect) { UNUSED; rt.Put(thisV, L"\x02px", Value::N(0)); return Value(); }
NATIVE(Ctx_getImageData) {
    UNUSED;
    double w = std::max(1.0, std::min(4096.0, rt.ToNum(A(2)))), h = std::max(1.0, std::min(4096.0, rt.ToNum(A(3))));
    if (std::isnan(w)) w = 1;
    if (std::isnan(h)) h = 1;
    size_t n = size_t(w) * size_t(h);
    Obj* arr = rt.NewTypedArray(TypedKind::Uint8Clamped, n * 4);
    Value px = rt.Get(thisV, L"\x02px");
    uint32_t c = px.IsNum() ? uint32_t(px.n) : 0;
    for (size_t i = 0; i < n; i++) {
        SetTypedElement(rt, *arr->x, i * 4 + 0, Value::N((c >> 16) & 255));
        SetTypedElement(rt, *arr->x, i * 4 + 1, Value::N((c >> 8) & 255));
        SetTypedElement(rt, *arr->x, i * 4 + 2, Value::N(c & 255));
        SetTypedElement(rt, *arr->x, i * 4 + 3, Value::N((c >> 24) & 255));
    }
    Obj* img = rt.NewObject();
    rt.DefineData(img, L"width", Value::N(w));
    rt.DefineData(img, L"height", Value::N(h));
    rt.DefineData(img, L"data", Value::O(arr));
    return Value::O(img);
}
NATIVE(Ctx_measureText) {
    UNUSED;
    Obj* m = rt.NewObject();
    rt.DefineData(m, L"width", Value::N(double(rt.ToStr(A(0)).size()) * 6.5));
    return Value::O(m);
}
NATIVE(Ctx_noop) { UNUSED; return Value(); }
NATIVE(El_getContext) {
    UNUSED;
    Node* n = N(rt, thisV);
    std::wstring kind = ToLower(rt.ToStr(A(0)));
    if (n->name != L"canvas" || kind != L"2d") return Value::Null_();   // webgl vb. desteklenmiyor
    Value cached = rt.Get(thisV, L"\x02ctx");
    if (cached.IsObj()) return cached;
    Obj* c = rt.NewObject(rt.ctors.count(L"CanvasRenderingContext2D") ? rt.Get(Value::O(rt.ctors[L"CanvasRenderingContext2D"]), L"prototype").o : nullptr);
    rt.DefineData(c, L"canvas", thisV);
    for (const wchar_t* k : {L"fillStyle", L"strokeStyle", L"shadowColor"}) rt.DefineData(c, k, Value::S(L"#000000"));
    rt.DefineData(c, L"font", Value::S(L"10px sans-serif"));
    rt.DefineData(c, L"globalAlpha", Value::N(1));
    rt.DefineData(c, L"lineWidth", Value::N(1));
    rt.DefineData(c, L"textAlign", Value::S(L"start"));
    rt.DefineData(c, L"textBaseline", Value::S(L"alphabetic"));
    rt.DefineData(c, L"globalCompositeOperation", Value::S(L"source-over"));
    rt.DefineData(thisV.o, L"\x02ctx", Value::O(c), false);
    return Value::O(c);
}
NATIVE(El_toDataURL) { UNUSED; return Value::S(L"data:,"); }

NATIVE(Text_ctor) {
    UNUSED;
    if (!rt.nativeNewTarget) rt.Throw(L"TypeError", L"Failed to construct 'Text': Please use the 'new' operator");
    return W(rt, NewNode(Doc(rt), Node::Text, A(0).IsUndef() ? L"" : rt.ToStr(A(0))));
}
NATIVE(Comment_ctor) {
    UNUSED;
    if (!rt.nativeNewTarget) rt.Throw(L"TypeError", L"Failed to construct 'Comment': Please use the 'new' operator");
    Node* c = NewNode(Doc(rt), Node::Comment, A(0).IsUndef() ? L"" : rt.ToStr(A(0)));
    Obj* w = rt.WrapNode(c);
    if (rt.commentProto) w->proto = rt.commentProto;
    return Value::O(w);
}
NATIVE(DocFrag_ctor) {
    UNUSED;
    if (!rt.nativeNewTarget) rt.Throw(L"TypeError", L"Failed to construct 'DocumentFragment': Please use the 'new' operator");
    return W(rt, NewNode(Doc(rt), Node::Elem, L"#fragment"));
}

void InstallShadowAndCE(Runtime& rt) {
    auto M = [&](Obj* o, const wchar_t* n, NativeFn f, int len) { rt.DefineMethod(o, n, f, len); };
    auto Acc = [&](Obj* o, const wchar_t* n, NativeFn get, NativeFn set) { rt.DefineAccessor(o, n, get, set); };
    Obj* EP = rt.elementProto;
    M(EP, L"attachShadow", El_attachShadow, 1);
    Acc(EP, L"shadowRoot", El_shadowRoot, nullptr);
    Acc(EP, L"assignedSlot", El_assignedSlot, nullptr);
    Acc(EP, L"slot", El_slot, El_setSlot);
    M(EP, L"assignedNodes", El_assignedNodes, 1);
    M(EP, L"assignedElements", El_assignedElements, 1);
    Acc(EP, L"content", El_templateContent, nullptr);
    if (rt.textProto) Acc(rt.textProto, L"assignedSlot", El_assignedSlot, nullptr);

    Obj* SRP = rt.NewObject(EP);
    rt.shadowRootProto = SRP;
    Acc(SRP, L"host", SR_host, nullptr);
    Acc(SRP, L"mode", SR_mode, nullptr);
    Acc(SRP, L"activeElement", SR_null, nullptr);
    Acc(SRP, L"delegatesFocus", SR_false, nullptr);
    Acc(SRP, L"clonable", SR_false, nullptr);
    Acc(SRP, L"serializable", SR_false, nullptr);
    Acc(SRP, L"slotAssignment", SR_named, nullptr);
    Acc(SRP, L"tagName", SR_null, nullptr);
    Acc(SRP, L"shadowRoot", SR_null, nullptr);
    M(SRP, L"getElementById", SR_getElementById, 1);
    rt.DefineData(SRP, L"\x01Symbol.toStringTag", Value::S(L"ShadowRoot"), false);
    NativeCtor(rt, L"ShadowRoot", Illegal_ctor, SRP);
    NativeCtor(rt, L"HTMLSlotElement", Illegal_ctor, EP);
    NativeCtor(rt, L"HTMLUnknownElement", Illegal_ctor, EP);

    Obj* ceProto = rt.NewObject();
    M(ceProto, L"define", CE_define, 2);
    M(ceProto, L"get", CE_get, 1);
    M(ceProto, L"getName", CE_getName, 1);
    M(ceProto, L"whenDefined", CE_whenDefined, 1);
    M(ceProto, L"upgrade", CE_upgrade, 1);
    NativeCtor(rt, L"CustomElementRegistry", Illegal_ctor, ceProto);

    // Window: window nesnesinin prototipi (ShadyDOM gibi polyfill'ler Window.prototype'i yamar)
    Obj* winP = rt.NewObject(rt.eventTargetProto ? rt.eventTargetProto : rt.objectProto);
    NativeCtor(rt, L"Window", Illegal_ctor, winP);
    rt.global->proto = winP;

    // <canvas>
    M(EP, L"getContext", El_getContext, 1);
    M(EP, L"toDataURL", El_toDataURL, 0);
    Obj* ctxP = rt.NewObject();
    M(ctxP, L"fillRect", Ctx_fillRect, 4);
    M(ctxP, L"clearRect", Ctx_clearRect, 4);
    M(ctxP, L"getImageData", Ctx_getImageData, 4);
    M(ctxP, L"measureText", Ctx_measureText, 1);
    for (const wchar_t* n : {L"beginPath", L"closePath", L"moveTo", L"lineTo", L"arc", L"arcTo", L"rect", L"fill", L"stroke", L"fillText",
                             L"strokeText", L"strokeRect", L"save", L"restore", L"translate", L"rotate", L"scale", L"setTransform",
                             L"resetTransform", L"transform", L"drawImage", L"putImageData", L"clip", L"bezierCurveTo", L"quadraticCurveTo",
                             L"setLineDash", L"ellipse", L"roundRect"})
        M(ctxP, n, Ctx_noop, 0);
    NativeCtor(rt, L"CanvasRenderingContext2D", Illegal_ctor, ctxP);
    NativeCtor(rt, L"HTMLCanvasElement", Illegal_ctor, EP);

    Obj* cssP = rt.NewObject();
    M(cssP, L"replaceSync", CSS_replaceSync, 1);
    M(cssP, L"replace", CSS_replace, 1);
    M(cssP, L"insertRule", CSS_insertRule, 2);
    M(cssP, L"deleteRule", [](Runtime&, Obj*, const Value&, std::vector<Value>&) { return Value(); }, 1);
    NativeCtor(rt, L"CSSStyleSheet", CSS_ctor, cssP);
    NativeCtor(rt, L"StyleSheet", Illegal_ctor, cssP);
    rt.DefineData(rt.global, L"customElements", Value::O(rt.NewObject(ceProto)), false);
}

// ======================================================================
//  Ek DOM API'leri (Polymer / ShadyDOM / YouTube'un kullandiklari)
// ======================================================================

// Agac sirasi icin kok -> dugum yolu (light agac)
std::vector<const Node*> PathFromRoot(const Node* n) {
    std::vector<const Node*> p;
    for (const Node* c = n; c && p.size() < 100000; c = c->parent) p.push_back(c);
    std::reverse(p.begin(), p.end());
    return p;
}
size_t ChildIndex(const Node* n) {
    if (!n->parent) return 0;
    auto& k = n->parent->kids;
    for (size_t i = 0; i < k.size(); i++) if (k[i].get() == n) return i;
    return 0;
}
NATIVE(Node_compareDocumentPosition) {
    UNUSED;
    Node* a = N(rt, thisV);
    Node* b = NOpt(A(0));
    if (!b) rt.Throw(L"TypeError", L"parameter 1 is not of type 'Node'");
    if (a == b) return Value::N(0);
    auto pa = PathFromRoot(a), pb = PathFromRoot(b);
    if (pa.front() != pb.front()) return Value::N(1 | 32 | (a < b ? 4 : 2));   // DISCONNECTED | IMPLEMENTATION_SPECIFIC
    size_t i = 0;
    while (i < pa.size() && i < pb.size() && pa[i] == pb[i]) i++;
    if (i == pa.size()) return Value::N(16 | 4);   // b, a'nin torunu: CONTAINED_BY | FOLLOWING
    if (i == pb.size()) return Value::N(8 | 2);    // b, a'nin atasi: CONTAINS | PRECEDING
    return Value::N(ChildIndex(pb[i]) > ChildIndex(pa[i]) ? 4 : 2);
}
bool NodesEqual(const Node* a, const Node* b, int depth) {
    if (a->kind != b->kind || depth > 400) return false;
    if (a->kind == Node::Text || a->kind == Node::Comment) return a->text == b->text;
    if (a->name != b->name || a->attrs.size() != b->attrs.size() || a->kids.size() != b->kids.size()) return false;
    for (auto& x : a->attrs) { const std::wstring* v = b->Attr(x.first.c_str()); if (!v || *v != x.second) return false; }
    for (size_t i = 0; i < a->kids.size(); i++) if (!NodesEqual(a->kids[i].get(), b->kids[i].get(), depth + 1)) return false;
    return true;
}
NATIVE(Node_isEqualNode) { UNUSED; Node* b = NOpt(A(0)); return Value::B(b && NodesEqual(N(rt, thisV), b, 0)); }
NATIVE(Node_isSameNode) { UNUSED; return Value::B(NOpt(A(0)) == N(rt, thisV)); }
NATIVE(Node_normalize) {
    UNUSED;
    Node* n = N(rt, thisV);
    std::vector<Node*> st{n};
    while (!st.empty()) {
        Node* c = st.back();
        st.pop_back();
        for (size_t i = 0; i < c->kids.size();) {
            Node* k = c->kids[i].get();
            if (k->kind == Node::Text) {
                if (k->text.empty()) { RemoveNodeCE(rt, Doc(rt), k); continue; }
                while (i + 1 < c->kids.size() && c->kids[i + 1]->kind == Node::Text) {
                    k->text += c->kids[i + 1]->text;
                    RemoveNodeCE(rt, Doc(rt), c->kids[i + 1].get());
                }
            } else st.push_back(k);
            i++;
        }
    }
    Dirty(rt);
    return Value();
}
NATIVE(Node_baseURI) { UNUSED; return Value::S(rt.host ? rt.host->PageUrl() : L"about:blank"); }
NATIVE(Node_lookupNamespaceURI) { UNUSED; return A(0).IsNullish() ? Value::S(L"http://www.w3.org/1999/xhtml") : Value::Null_(); }
NATIVE(El_namespaceURI) {
    UNUSED;
    Node* n = N(rt, thisV);
    if (n->kind != Node::Elem) return Value::Null_();
    for (const Node* p = n; p; p = p->parent) {
        if (p->name == L"svg") return Value::S(L"http://www.w3.org/2000/svg");
        if (p->name == L"math") return Value::S(L"http://www.w3.org/1998/Math/MathML");
        if (p->name == L"foreignobject") break;
    }
    return Value::S(L"http://www.w3.org/1999/xhtml");
}
NATIVE(El_prefix) { UNUSED; return Value::Null_(); }
// *NS ozniteliklerde ad alani yok sayilir (yerel ad kullanilir)
std::wstring LocalName(const std::wstring& q) { size_t c = q.find(L':'); return c == std::wstring::npos ? q : q.substr(c + 1); }
NATIVE(El_getAttributeNS) { UNUSED; auto* v = N(rt, thisV)->Attr(ToLower(LocalName(rt.ToStr(A(1)))).c_str()); return v ? Value::S(*v) : Value::Null_(); }
NATIVE(El_setAttributeNS) { UNUSED; Node* n = N(rt, thisV); SetAttr(rt, n, rt.ToStr(A(1)).find(L"xlink:") == 0 ? rt.ToStr(A(1)) : LocalName(rt.ToStr(A(1))), rt.ToStr(A(2))); Dirty(rt); return Value(); }
NATIVE(El_removeAttributeNS) { UNUSED; RemoveAttr(rt, N(rt, thisV), LocalName(rt.ToStr(A(1)))); Dirty(rt); return Value(); }
NATIVE(El_hasAttributeNS) { UNUSED; return Value::B(N(rt, thisV)->Attr(ToLower(LocalName(rt.ToStr(A(1)))).c_str()) != nullptr); }
NATIVE(El_getAttributeNode) {
    UNUSED;
    Node* n = N(rt, thisV);
    std::wstring k = ToLower(rt.ToStr(A(0)));
    auto* v = n->Attr(k.c_str());
    if (!v) return Value::Null_();
    Obj* o = rt.NewObject(rt.ctors.count(L"Attr") ? rt.Get(Value::O(rt.ctors[L"Attr"]), L"prototype").o : nullptr);
    rt.DefineData(o, L"name", Value::S(k));
    rt.DefineData(o, L"localName", Value::S(k));
    rt.DefineData(o, L"value", Value::S(*v));
    rt.DefineData(o, L"nodeValue", Value::S(*v));
    rt.DefineData(o, L"namespaceURI", Value::Null_());
    rt.DefineData(o, L"prefix", Value::Null_());
    rt.DefineData(o, L"specified", Value::B(true));
    rt.DefineData(o, L"nodeType", Value::N(2));
    rt.DefineData(o, L"ownerElement", thisV);
    return Value::O(o);
}
NATIVE(El_insertAdjacentText) {
    UNUSED;
    Node* n = N(rt, thisV);
    std::wstring pos = ToLower(rt.ToStr(A(0)));
    Node* t = NewNode(Doc(rt), Node::Text, rt.ToStr(A(1)));
    if (pos == L"beforebegin" && n->parent) InsertNodes(rt, n->parent, {t}, n);
    else if (pos == L"afterbegin") InsertNodes(rt, n, {t}, n->kids.empty() ? nullptr : n->kids.front().get());
    else if (pos == L"beforeend") InsertNodes(rt, n, {t}, nullptr);
    else if (pos == L"afterend" && n->parent) InsertNodes(rt, n->parent, {t}, Sibling(n, 1, false));
    else if (pos != L"beforebegin" && pos != L"afterend") rt.Throw(L"SyntaxError", L"Invalid position for insertAdjacentText");
    return Value();
}
NATIVE(El_replaceChildren) {
    UNUSED;
    Node* n = N(rt, thisV);
    std::vector<Node*> add;
    for (auto& a : args) for (Node* x : FragmentKids(ToNodeArg(rt, a))) add.push_back(x);
    while (!n->kids.empty()) RemoveNodeCE(rt, Doc(rt), n->kids.back().get());
    InsertNodes(rt, n, add, nullptr);
    Dirty(rt);
    return Value();
}
NATIVE(El_tabIndex) {
    UNUSED;
    Node* n = N(rt, thisV);
    if (auto* t = n->Attr(L"tabindex")) { double v = rt.ToNum(Value::S(*t)); if (!std::isnan(v)) return Value::N(std::trunc(v)); }
    const std::wstring& t = n->name;
    bool focusable = t == L"input" || t == L"button" || t == L"select" || t == L"textarea" || (t == L"a" && n->Attr(L"href")) || t == L"iframe";
    return Value::N(focusable ? 0 : -1);
}
NATIVE(El_setTabIndex) { UNUSED; SetAttr(rt, N(rt, thisV), L"tabindex", Runtime::NumToStr(std::trunc(rt.ToNum(A(0))))); return Value(); }
NATIVE(El_dir) { UNUSED; auto* v = N(rt, thisV)->Attr(L"dir"); return Value::S(v ? *v : L""); }
NATIVE(El_setDir) { UNUSED; SetAttr(rt, N(rt, thisV), L"dir", rt.ToStr(A(0))); Dirty(rt); return Value(); }
NATIVE(El_lang) { UNUSED; auto* v = N(rt, thisV)->Attr(L"lang"); return Value::S(v ? *v : L""); }
NATIVE(El_setLang) { UNUSED; SetAttr(rt, N(rt, thisV), L"lang", rt.ToStr(A(0))); return Value(); }
NATIVE(El_inert) { UNUSED; return Value::B(N(rt, thisV)->Attr(L"inert") != nullptr); }
NATIVE(El_setInert) { UNUSED; Node* n = N(rt, thisV); if (rt.Truthy(A(0))) SetAttr(rt, n, L"inert", L""); else RemoveAttr(rt, n, L"inert"); return Value(); }
NATIVE(El_contentEditable) { UNUSED; auto* v = N(rt, thisV)->Attr(L"contenteditable"); return Value::S(v ? (v->empty() ? L"true" : *v) : L"inherit"); }
NATIVE(El_isContentEditable) {
    UNUSED;
    for (Node* p = N(rt, thisV); p; p = p->parent) if (auto* v = p->Attr(L"contenteditable")) return Value::B(*v != L"false");
    return Value::B(false);
}
NATIVE(El_getElementsByTagNameNS) { UNUSED; std::vector<Value> a{A(1)}; return El_getElementsByTagName(rt, self, thisV, a); }
NATIVE(El_emptyArray) { UNUSED; return Value::O(rt.NewArray(0)); }
NATIVE(El_rejectPromise) {
    UNUSED;
    Obj* p = rt.NewPromise();
    rt.RejectPromise(p, Value::O(rt.NewError(L"TypeError", L"merOS Shield: bu islem desteklenmiyor")));
    return Value::O(p);
}

// ---- Text / CharacterData ----
Node* TextNode(Runtime& rt, const Value& v) {
    Node* n = N(rt, v);
    if (n->kind != Node::Text && n->kind != Node::Comment) rt.Throw(L"TypeError", L"Illegal invocation");
    return n;
}
size_t Off(Runtime& rt, const Value& v, size_t len) {
    double d = rt.ToNum(v);
    if (std::isnan(d) || d < 0) d = 0;
    if (d > double(len)) rt.Throw(L"Error", L"IndexSizeError: The offset is larger than the data's length.");
    return size_t(d);
}
NATIVE(Text_length) { UNUSED; return Value::N(double(TextNode(rt, thisV)->text.size())); }
NATIVE(Text_appendData) { UNUSED; Node* n = TextNode(rt, thisV); std::wstring old = n->text; n->text += rt.ToStr(A(0)); Dirty(rt); MOChar(rt, n, old); return Value(); }
NATIVE(Text_insertData) { UNUSED; Node* n = TextNode(rt, thisV); std::wstring old = n->text; n->text.insert(Off(rt, A(0), n->text.size()), rt.ToStr(A(1))); Dirty(rt); MOChar(rt, n, old); return Value(); }
NATIVE(Text_deleteData) {
    UNUSED;
    Node* n = TextNode(rt, thisV);
    size_t o = Off(rt, A(0), n->text.size());
    n->text.erase(o, size_t(std::max(0.0, rt.ToNum(A(1)))));
    Dirty(rt);
    return Value();
}
NATIVE(Text_replaceData) {
    UNUSED;
    Node* n = TextNode(rt, thisV);
    size_t o = Off(rt, A(0), n->text.size());
    n->text.replace(o, size_t(std::max(0.0, rt.ToNum(A(1)))), rt.ToStr(A(2)));
    Dirty(rt);
    return Value();
}
NATIVE(Text_substringData) {
    UNUSED;
    Node* n = TextNode(rt, thisV);
    size_t o = Off(rt, A(0), n->text.size());
    return Value::S(n->text.substr(o, size_t(std::max(0.0, rt.ToNum(A(1))))));
}
NATIVE(Text_splitText) {
    UNUSED;
    Node* n = TextNode(rt, thisV);
    size_t o = Off(rt, A(0), n->text.size());
    Node* t = NewNode(Doc(rt), Node::Text, n->text.substr(o));
    n->text.erase(o);
    if (n->parent) InsertNodes(rt, n->parent, {t}, Sibling(n, 1, false));
    Dirty(rt);
    return W(rt, t);
}

// ---- Range: createContextualFragment ve temel sinirlar ----
NATIVE(Range_createContextualFragment) {
    UNUSED;
    Document& d = Doc(rt);
    Node* frag = NewNode(d, Node::Elem, L"#fragment");
    for (auto& f : ParseFragment(rt.ToStr(A(0)), d)) { f->parent = frag; frag->kids.push_back(std::move(f)); }
    return W(rt, frag);
}
NATIVE(Range_set) {
    UNUSED;
    std::wstring nm = self && self->x ? self->x->name : L"";
    bool start = nm.find(L"Start") != std::wstring::npos || nm == L"selectNode" || nm == L"selectNodeContents";
    Value node = A(0);
    double off = A(1).IsUndef() ? 0 : rt.ToNum(A(1));
    if (nm == L"selectNodeContents") {
        Node* n = NOpt(node);
        rt.Put(thisV, L"startContainer", node); rt.Put(thisV, L"startOffset", Value::N(0));
        rt.Put(thisV, L"endContainer", node); rt.Put(thisV, L"endOffset", Value::N(n ? double(n->kind == Node::Text ? n->text.size() : n->kids.size()) : 0));
    } else if (nm == L"selectNode") {
        Node* n = NOpt(node);
        Value par = n && n->parent ? W(rt, n->parent) : Value::Null_();
        double idx = n ? double(ChildIndex(n)) : 0;
        rt.Put(thisV, L"startContainer", par); rt.Put(thisV, L"startOffset", Value::N(idx));
        rt.Put(thisV, L"endContainer", par); rt.Put(thisV, L"endOffset", Value::N(idx + 1));
    } else if (start) {
        rt.Put(thisV, L"startContainer", node); rt.Put(thisV, L"startOffset", Value::N(off));
    } else {
        rt.Put(thisV, L"endContainer", node); rt.Put(thisV, L"endOffset", Value::N(off));
    }
    rt.Put(thisV, L"collapsed", Value::B(rt.StrictEq(rt.Get(thisV, L"startContainer"), rt.Get(thisV, L"endContainer")) &&
                                         rt.StrictEq(rt.Get(thisV, L"startOffset"), rt.Get(thisV, L"endOffset"))));
    rt.Put(thisV, L"commonAncestorContainer", rt.Get(thisV, L"startContainer"));
    return Value();
}
NATIVE(Range_collapse) {
    UNUSED;
    bool toStart = rt.Truthy(A(0));
    if (toStart) { rt.Put(thisV, L"endContainer", rt.Get(thisV, L"startContainer")); rt.Put(thisV, L"endOffset", rt.Get(thisV, L"startOffset")); }
    else { rt.Put(thisV, L"startContainer", rt.Get(thisV, L"endContainer")); rt.Put(thisV, L"startOffset", rt.Get(thisV, L"endOffset")); }
    rt.Put(thisV, L"collapsed", Value::B(true));
    return Value();
}
NATIVE(Range_rect) {
    UNUSED;
    Obj* r = rt.NewObject();
    for (const wchar_t* k : {L"x", L"y", L"top", L"left", L"right", L"bottom", L"width", L"height"}) rt.DefineData(r, k, Value::N(0));
    return Value::O(r);
}
Obj* NewRange(Runtime& rt) {
    Obj* proto = rt.ctors.count(L"Range") ? rt.Get(Value::O(rt.ctors[L"Range"]), L"prototype").o : nullptr;
    Obj* r = rt.NewObject(proto);
    Value docW = W(rt, Doc(rt).root.get());
    for (const wchar_t* k : {L"startContainer", L"endContainer", L"commonAncestorContainer"}) rt.DefineData(r, k, docW);
    rt.DefineData(r, L"startOffset", Value::N(0));
    rt.DefineData(r, L"endOffset", Value::N(0));
    rt.DefineData(r, L"collapsed", Value::B(true));
    return r;
}
NATIVE(Range_ctor) { UNUSED; return Value::O(NewRange(rt)); }
NATIVE(Doc_createRange) { UNUSED; return Value::O(NewRange(rt)); }
NATIVE(Range_clone) {
    UNUSED;
    Obj* r = NewRange(rt);
    for (const wchar_t* k : {L"startContainer", L"endContainer", L"commonAncestorContainer", L"startOffset", L"endOffset", L"collapsed"})
        rt.Put(Value::O(r), k, rt.Get(thisV, k));
    return Value::O(r);
}
NATIVE(Range_toString) {
    UNUSED;
    Node* s = NOpt(rt.Get(thisV, L"startContainer"));
    Node* e = NOpt(rt.Get(thisV, L"endContainer"));
    if (s && s == e && s->kind == Node::Text) {
        size_t a = size_t(std::max(0.0, rt.ToNum(rt.Get(thisV, L"startOffset")))), b = size_t(std::max(0.0, rt.ToNum(rt.Get(thisV, L"endOffset"))));
        if (a < b && b <= s->text.size()) return Value::S(s->text.substr(a, b - a));
    }
    return Value::S(L"");
}

void InstallDomExtras(Runtime& rt) {
    auto M = [&](Obj* o, const wchar_t* n, NativeFn f, int len) { rt.DefineMethod(o, n, f, len); };
    auto Acc = [&](Obj* o, const wchar_t* n, NativeFn get, NativeFn set) { rt.DefineAccessor(o, n, get, set); };
    Obj* NP = rt.nodeProto;
    Obj* EP = rt.elementProto;
    M(NP, L"compareDocumentPosition", Node_compareDocumentPosition, 1);
    M(NP, L"isEqualNode", Node_isEqualNode, 1);
    M(NP, L"isSameNode", Node_isSameNode, 1);
    M(NP, L"normalize", Node_normalize, 0);
    M(NP, L"lookupNamespaceURI", Node_lookupNamespaceURI, 1);
    M(NP, L"isDefaultNamespace", [](Runtime&, Obj*, const Value&, std::vector<Value>& a) { return Value::B(a.empty() || a[0].IsNullish()); }, 1);
    Acc(NP, L"baseURI", Node_baseURI, nullptr);
    for (auto& kv : std::vector<std::pair<const wchar_t*, double>>{{L"DOCUMENT_POSITION_DISCONNECTED", 1}, {L"DOCUMENT_POSITION_PRECEDING", 2},
             {L"DOCUMENT_POSITION_FOLLOWING", 4}, {L"DOCUMENT_POSITION_CONTAINS", 8}, {L"DOCUMENT_POSITION_CONTAINED_BY", 16},
             {L"DOCUMENT_POSITION_IMPLEMENTATION_SPECIFIC", 32}}) {
        rt.DefineData(NP, kv.first, Value::N(kv.second), false);
        if (rt.ctors.count(L"Node")) rt.DefineData(rt.ctors[L"Node"], kv.first, Value::N(kv.second), false);
    }
    Acc(EP, L"namespaceURI", El_namespaceURI, nullptr);
    Acc(EP, L"prefix", El_prefix, nullptr);
    M(EP, L"getAttributeNS", El_getAttributeNS, 2);
    M(EP, L"setAttributeNS", El_setAttributeNS, 3);
    M(EP, L"removeAttributeNS", El_removeAttributeNS, 2);
    M(EP, L"hasAttributeNS", El_hasAttributeNS, 2);
    M(EP, L"getAttributeNode", El_getAttributeNode, 1);
    M(EP, L"insertAdjacentText", El_insertAdjacentText, 2);
    M(EP, L"replaceChildren", El_replaceChildren, 0);
    M(EP, L"getElementsByTagNameNS", El_getElementsByTagNameNS, 2);
    M(rt.documentProto, L"getElementsByTagNameNS", El_getElementsByTagNameNS, 2);
    M(rt.documentProto, L"replaceChildren", El_replaceChildren, 0);
    M(rt.documentProto, L"createRange", Doc_createRange, 0);
    M(rt.documentProto, L"compareDocumentPosition", Node_compareDocumentPosition, 1);
    Acc(EP, L"tabIndex", El_tabIndex, El_setTabIndex);
    Acc(EP, L"dir", El_dir, El_setDir);
    Acc(EP, L"lang", El_lang, El_setLang);
    Acc(EP, L"inert", El_inert, El_setInert);
    Acc(EP, L"contentEditable", El_contentEditable, nullptr);
    Acc(EP, L"isContentEditable", El_isContentEditable, nullptr);
    M(EP, L"getAnimations", El_emptyArray, 0);
    M(EP, L"getClientRects", El_emptyArray, 0);
    M(EP, L"requestFullscreen", El_rejectPromise, 0);
    M(EP, L"requestPointerLock", El_rejectPromise, 0);
    Obj* TP = rt.textProto;
    Acc(TP, L"length", Text_length, nullptr);
    M(TP, L"appendData", Text_appendData, 1);
    M(TP, L"insertData", Text_insertData, 2);
    M(TP, L"deleteData", Text_deleteData, 2);
    M(TP, L"replaceData", Text_replaceData, 3);
    M(TP, L"substringData", Text_substringData, 2);
    M(TP, L"splitText", Text_splitText, 1);
    Obj* RP = rt.NewObject();
    for (const wchar_t* n : {L"setStart", L"setEnd", L"setStartBefore", L"setStartAfter", L"setEndBefore", L"setEndAfter", L"selectNode", L"selectNodeContents"})
        M(RP, n, Range_set, 2);
    M(RP, L"collapse", Range_collapse, 1);
    M(RP, L"cloneRange", Range_clone, 0);
    M(RP, L"createContextualFragment", Range_createContextualFragment, 1);
    M(RP, L"getBoundingClientRect", Range_rect, 0);
    M(RP, L"getClientRects", El_emptyArray, 0);
    M(RP, L"toString", Range_toString, 0);
    for (const wchar_t* n : {L"detach", L"deleteContents", L"insertNode", L"surroundContents"}) M(RP, n, Ctx_noop, 1);
    NativeCtor(rt, L"Range", Range_ctor, RP);
    NativeCtor(rt, L"AbstractRange", Illegal_ctor, RP);
    NativeCtor(rt, L"StaticRange", Illegal_ctor, RP);
    // instanceof / prototip yamalari icin kurucular (DOM listeleri merJS'te dizi olarak doner)
    Obj* listP = rt.NewObject(rt.arrayProto);
    NativeCtor(rt, L"NodeList", Illegal_ctor, listP);
    NativeCtor(rt, L"HTMLCollection", Illegal_ctor, rt.NewObject(rt.arrayProto));
    NativeCtor(rt, L"NamedNodeMap", Illegal_ctor, rt.NewObject(rt.arrayProto));
    NativeCtor(rt, L"DOMTokenList", Illegal_ctor, rt.classListProto);
    NativeCtor(rt, L"Attr", Illegal_ctor, rt.NewObject(rt.nodeProto));
    NativeCtor(rt, L"Selection", Illegal_ctor, rt.NewObject());
    NativeCtor(rt, L"FontFace", Illegal_ctor, rt.NewObject());
    NativeCtor(rt, L"FontFaceSet", Illegal_ctor, rt.NewObject(rt.eventTargetProto));
}

// Saf JS ile yazilabilen tamamlayicilar (yerlesik baslangic betigi)
// MSVC tek dize sabitini ~16 KB ile sinirlar (C2026): betik parcalar halinde tutulur
const wchar_t* const kDomPreludeParts[] = {
LR"JS((function () {
  'use strict';
  var g = globalThis;
  function def(o, k, v) { if (!(k in o)) Object.defineProperty(o, k, { value: v, writable: true, configurable: true }); }
  def(Object, 'getOwnPropertyDescriptors', function (o) {
    var r = {}, ks = Object.getOwnPropertyNames(o);
    if (Object.getOwnPropertySymbols) ks = ks.concat(Object.getOwnPropertySymbols(o));
    for (var i = 0; i < ks.length; i++) { var d = Object.getOwnPropertyDescriptor(o, ks[i]); if (d) r[ks[i]] = d; }
    return r;
  });
  if (typeof g.WeakRef === 'undefined') {
    g.WeakRef = function WeakRef(t) { if (!(this instanceof WeakRef)) throw new TypeError("Constructor WeakRef requires 'new'"); this._t = t; };
    g.WeakRef.prototype.deref = function () { return this._t; };
  }
  if (typeof g.FinalizationRegistry === 'undefined') {
    g.FinalizationRegistry = function FinalizationRegistry(cb) { this._cb = cb; };
    g.FinalizationRegistry.prototype.register = function () {};
    g.FinalizationRegistry.prototype.unregister = function () { return false; };
  }
  var css = g.CSS || (g.CSS = {});
  def(css, 'escape', function (v) {
    var s = String(v), out = '', n = s.length, first = s.charCodeAt(0);
    for (var i = 0; i < n; i++) {
      var c = s.charCodeAt(i);
      if (c === 0) { out += '�'; continue; }
      if ((c >= 1 && c <= 31) || c === 127 || (i === 0 && c >= 48 && c <= 57) || (i === 1 && c >= 48 && c <= 57 && first === 45)) { out += '\\' + c.toString(16) + ' '; continue; }
      if (i === 0 && n === 1 && c === 45) { out += '\\' + s.charAt(i); continue; }
      if (c >= 128 || c === 45 || c === 95 || (c >= 48 && c <= 57) || (c >= 65 && c <= 90) || (c >= 97 && c <= 122)) { out += s.charAt(i); continue; }
      out += '\\' + s.charAt(i);
    }
    return out;
  });
  def(css, 'supports', function (p, v) {
    var t = (arguments.length > 1 ? p + ':' + v : String(p)).toLowerCase();
    return !/subgrid|masonry|anchor\(|-moz-|-ms-|paint\(|element\(/.test(t);
  });
  def(css, 'registerProperty', function () {});
  // DOMException
  if (typeof g.DOMException !== 'function') {
    var codes = { IndexSizeError: 1, HierarchyRequestError: 3, WrongDocumentError: 4, InvalidCharacterError: 5, NoModificationAllowedError: 7,
      NotFoundError: 8, NotSupportedError: 9, InvalidStateError: 11, SyntaxError: 12, InvalidModificationError: 13, NamespaceError: 14,
      InvalidAccessError: 15, SecurityError: 18, NetworkError: 19, AbortError: 20, URLMismatchError: 21, QuotaExceededError: 22,
      TimeoutError: 23, InvalidNodeTypeError: 24, DataCloneError: 25 };
    var DE = function DOMException(message, name) {
      if (!(this instanceof DE)) throw new TypeError("Failed to construct 'DOMException': Please use the 'new' operator");
      var e = new Error(message === undefined ? '' : String(message));
      Object.defineProperty(this, 'message', { value: e.message, configurable: true, writable: true });
)JS",
LR"JS(      Object.defineProperty(this, 'name', { value: name === undefined ? 'Error' : String(name), configurable: true, writable: true });
      Object.defineProperty(this, 'code', { value: codes[this.name] || 0, configurable: true });
      Object.defineProperty(this, 'stack', { value: e.stack, configurable: true, writable: true });
    };
    DE.prototype = Object.create(Error.prototype, { constructor: { value: DE, writable: true, configurable: true } });
    DE.prototype.toString = function () { return this.name + ': ' + this.message; };
    for (var cn in codes) DE[cn.replace(/([a-z])([A-Z])/g, '$1_$2').toUpperCase().replace(/_ERROR$/, '_ERR')] = codes[cn];
    g.DOMException = DE;
  }
  // AbortController / AbortSignal (olaylar, reason, throwIfAborted, abort/timeout/any)
  (function () {
    var AS = function AbortSignal() { throw new TypeError('Illegal constructor'); };
    AS.prototype = Object.create(EventTarget.prototype, { constructor: { value: AS, writable: true, configurable: true } });
    function mk() { var s = new EventTarget(); Object.setPrototypeOf(s, AS.prototype); s.aborted = false; s.reason = undefined; s.onabort = null; return s; }
    function doAbort(s, reason) {
      if (s.aborted) return;
      s.aborted = true;
      s.reason = reason === undefined ? new DOMException('signal is aborted without reason', 'AbortError') : reason;
      s.dispatchEvent(new Event('abort'));
    }
    AS.prototype.throwIfAborted = function () { if (this.aborted) throw this.reason; };
    AS.abort = function (r) { var s = mk(); doAbort(s, r); return s; };
    AS.timeout = function (ms) { var s = mk(); setTimeout(function () { doAbort(s, new DOMException('signal timed out', 'TimeoutError')); }, ms); return s; };
    AS.any = function (list) {
      var s = mk(), arr = Array.from(list);
      for (var i = 0; i < arr.length; i++) if (arr[i].aborted) { doAbort(s, arr[i].reason); return s; }
      arr.forEach(function (x) { x.addEventListener('abort', function () { doAbort(s, x.reason); }); });
      return s;
    };
    var AC = function AbortController() {
      if (!(this instanceof AC)) throw new TypeError("Failed to construct 'AbortController': Please use the 'new' operator");
      Object.defineProperty(this, 'signal', { value: mk(), enumerable: true, configurable: true });
    };
    AC.prototype.abort = function (r) { doAbort(this.signal, r); };
    g.AbortSignal = AS;
    g.AbortController = AC;
  })();
  // MessageChannel / MessagePort / window.postMessage / BroadcastChannel (gorev olarak, eszamansiz teslim)
  (function () {
    function msgEvent(data, origin, source, ports) {
      var e = new Event('message');
      e.data = data; e.origin = origin || ''; e.lastEventId = ''; e.source = source || null; e.ports = ports || [];
      return e;
    }
    function clone(d) { try { return typeof structuredClone === 'function' ? structuredClone(d) : d; } catch (x) { return d; } }
)JS",
LR"JS(    var MP = function MessagePort() { throw new TypeError('Illegal constructor'); };
    MP.prototype = Object.create(EventTarget.prototype, { constructor: { value: MP, writable: true, configurable: true } });
    // Port ileti kuyrugu: start() cagrilana ya da onmessage atanana kadar iletiler bekletilir (HTML spec)
    function mkPort() {
      var p = new EventTarget(); Object.setPrototypeOf(p, MP.prototype);
      var om = null;
      Object.defineProperty(p, 'onmessage', { get: function () { return om; }, set: function (v) { om = typeof v === 'function' ? v : null; if (om) p.start(); }, configurable: true, enumerable: true });
      p.onmessageerror = null; p._other = null; p._closed = false; p._started = false; p._q = [];
      return p;
    }
    function flush(p) {
      if (!p._q.length) return;
      var q = p._q; p._q = [];
      q.forEach(function (it) { setTimeout(function () { if (!p._closed) p.dispatchEvent(msgEvent(it[0], '', null, it[1])); }, 0); });
    }
    MP.prototype.postMessage = function (data, transfer) {
      var target = this._other;
      if (!target || this._closed || target._closed) return;
      var d = clone(data);
      var t = Array.isArray(transfer) ? transfer : (transfer && transfer.transfer) || [];
      target._q.push([d, t.filter(function (x) { return x instanceof MP; })]);
      if (target._started) flush(target);
    };
    MP.prototype.start = function () { if (this._started) return; this._started = true; flush(this); };
    MP.prototype.close = function () { this._closed = true; };
    var MC = function MessageChannel() {
      if (!(this instanceof MC)) throw new TypeError("Failed to construct 'MessageChannel': Please use the 'new' operator");
      var a = mkPort(), b = mkPort();
      a._other = b; b._other = a;
      Object.defineProperty(this, 'port1', { value: a, enumerable: true });
      Object.defineProperty(this, 'port2', { value: b, enumerable: true });
    };
    g.MessagePort = MP;
    g.MessageChannel = MC;
    g.postMessage = function (data, targetOrigin) {
      var d = clone(data), origin = (g.location && g.location.origin) || '';
      setTimeout(function () { g.dispatchEvent(msgEvent(d, origin, g)); if (typeof g.onmessage === 'function') g.onmessage(msgEvent(d, origin, g)); }, 0);
    };
    var chans = {};
    var BC = function BroadcastChannel(name) {
      if (!(this instanceof BC)) throw new TypeError("Failed to construct 'BroadcastChannel': Please use the 'new' operator");
      var t = new EventTarget(); Object.setPrototypeOf(t, BC.prototype);
      t.name = String(name); t.onmessage = null; t._closed = false;
      (chans[t.name] || (chans[t.name] = [])).push(t);
      return t;
    };
    BC.prototype = Object.create(EventTarget.prototype, { constructor: { value: BC, writable: true, configurable: true } });
    BC.prototype.postMessage = function (data) {
      var self = this, d = clone(data);
      (chans[this.name] || []).forEach(function (c) { if (c !== self && !c._closed) setTimeout(function () { c.dispatchEvent(msgEvent(d)); }, 0); });
    };
    BC.prototype.close = function () { this._closed = true; var l = chans[this.name] || []; var i = l.indexOf(this); if (i >= 0) l.splice(i, 1); };
    g.BroadcastChannel = BC;
  })();
  // Secim (Selection) ve yazi tipleri (document.fonts)
  var sel = Object.create(Selection.prototype, {
    rangeCount: { value: 0, writable: true }, isCollapsed: { value: true, writable: true }, type: { value: 'None', writable: true },
    anchorNode: { value: null, writable: true }, focusNode: { value: null, writable: true }, anchorOffset: { value: 0, writable: true }, focusOffset: { value: 0, writable: true }
  });
)JS",
LR"JS(  ['removeAllRanges', 'addRange', 'removeRange', 'collapse', 'collapseToStart', 'collapseToEnd', 'selectAllChildren', 'extend', 'setBaseAndExtent', 'empty', 'modify']
    .forEach(function (m) { sel[m] = function () {}; });
  sel.getRangeAt = function () { throw new Error('IndexSizeError: There is no range at this index'); };
  sel.containsNode = function () { return false; };
  sel.toString = function () { return ''; };
  g.getSelection = function () { return sel; };
  if (g.document) {
    document.getSelection = g.getSelection;
    var fonts = Object.create(FontFaceSet.prototype);
    fonts.status = 'loaded';
    fonts.size = 0;
    fonts.ready = Promise.resolve(fonts);
    fonts.check = function () { return true; };
    fonts.load = function () { return Promise.resolve([]); };
    fonts.add = function () { return fonts; };
    fonts.delete = function () { return false; };
    fonts.clear = function () {};
    fonts.forEach = function () {};
    fonts.onloadingdone = null;
    Object.defineProperty(document, 'fonts', { value: fonts, configurable: true });
    if (!('styleSheets' in document)) Object.defineProperty(document, 'styleSheets', { get: function () { return []; }, configurable: true });
    if (!('dir' in document)) Object.defineProperty(document, 'dir', { get: function () { var h = document.documentElement; return h ? (h.getAttribute('dir') || '') : ''; }, configurable: true });
    if (!document.elementFromPoint) document.elementFromPoint = function () { return null; };
    if (!document.elementsFromPoint) document.elementsFromPoint = function () { return []; };
  }
  // el.attributes: item() / getNamedItem()
  var ad = Object.getOwnPropertyDescriptor(Element.prototype, 'attributes');
  if (ad && ad.get) {
    var nativeGet = ad.get;
    Object.defineProperty(Element.prototype, 'attributes', { configurable: true, get: function () {
      var a = nativeGet.call(this);
      a.item = function (i) { return this[i] || null; };
      a.getNamedItem = function (n) { n = String(n).toLowerCase(); for (var i = 0; i < this.length; i++) if (this[i].name === n) return this[i]; return null; };
      return a;
    } });
  }
  // part (::part) belirtec listesi: classList benzeri basit nesne
  if (!('part' in Element.prototype)) Object.defineProperty(Element.prototype, 'part', { configurable: true, get: function () {
    var el = this, list = function () { return (el.getAttribute('part') || '').split(/\s+/).filter(Boolean); };
    return { get length() { return list().length; }, contains: function (t) { return list().indexOf(t) >= 0; },
      add: function () { var l = list(); for (var i = 0; i < arguments.length; i++) if (l.indexOf(arguments[i]) < 0) l.push(arguments[i]); el.setAttribute('part', l.join(' ')); },
      remove: function () { var r = [].slice.call(arguments); el.setAttribute('part', list().filter(function (x) { return r.indexOf(x) < 0; }).join(' ')); },
)JS",
LR"JS(      toString: function () { return list().join(' '); }, get value() { return list().join(' '); } };
  } });
})();
)JS",
// --- Streams (kaynak: tests/js/streams_prelude.js) ---
LR"JS(// WHATWG Streams (sade): ReadableStream, WritableStream, TransformStream, TextDecoderStream, TextEncoderStream
// ve Response.body. merJS prelude'una gomulur (js_dom.cpp kDomPreludeParts); bu dosya kaynak/test kopyasidir.
(function () {
  var g = typeof globalThis !== 'undefined' ? globalThis : this;
  if (typeof g.ReadableStream !== 'undefined') return;
  function resolved(v) { return Promise.resolve(v); }
  function Deferred() { var d = this; this.promise = new Promise(function (r, j) { d.resolve = r; d.reject = j; }); }

  function ReadableStreamDefaultController(stream) { this._s = stream; }
  Object.defineProperty(ReadableStreamDefaultController.prototype, 'desiredSize', { configurable: true, get: function () {
    var s = this._s; if (s._state === 'errored') return null; if (s._state === 'closed') return 0;
    return s._hwm - s._queue.length; } });
  ReadableStreamDefaultController.prototype.enqueue = function (chunk) {
    var s = this._s;
    if (s._closeRequested || s._state !== 'readable') throw new TypeError('Cannot enqueue a chunk into a closed ReadableStream');
    if (s._reads.length) s._reads.shift().resolve({ value: chunk, done: false });
    else s._queue.push(chunk);
    s._pullIfNeeded();
  };
  ReadableStreamDefaultController.prototype.close = function () {
    var s = this._s;
    if (s._closeRequested || s._state !== 'readable') throw new TypeError('Cannot close a closed ReadableStream');
    s._closeRequested = true;
    if (!s._queue.length) s._finishClose();
  };
  ReadableStreamDefaultController.prototype.error = function (e) { this._s._error(e); };

  function ReadableStream(source, strategy) {
    if (!(this instanceof ReadableStream)) throw new TypeError("Failed to construct 'ReadableStream': Please use the 'new' operator");
    source = source || {};
    this._src = source; this._state = 'readable'; this._queue = []; this._reads = []; this._reader = null;
    this._closeRequested = false; this._pulling = false; this._pullAgain = false; this._started = false; this._err = undefined;
    this._hwm = strategy && typeof strategy.highWaterMark === 'number' ? strategy.highWaterMark : 1;
    this._ctl = new ReadableStreamDefaultController(this);
    var self = this;
    var r;
    try { r = typeof source.start === 'function' ? source.start.call(source, this._ctl) : undefined; } catch (e) { this._error(e); return; }
    resolved(r).then(function () { self._started = true; self._pullIfNeeded(); }, function (e) { self._error(e); });
)JS",
LR"JS(  }
  ReadableStream.prototype._pullIfNeeded = function () {
    var self = this;
    if (!this._started || this._state !== 'readable' || this._closeRequested || typeof this._src.pull !== 'function') return;
    if (this._queue.length >= this._hwm && !this._reads.length) return;
    if (this._pulling) { this._pullAgain = true; return; }
    this._pulling = true;
    var r;
    try { r = this._src.pull.call(this._src, this._ctl); } catch (e) { this._error(e); return; }
    resolved(r).then(function () {
      self._pulling = false;
      if (self._pullAgain) { self._pullAgain = false; self._pullIfNeeded(); }
    }, function (e) { self._error(e); });
  };
  ReadableStream.prototype._finishClose = function () {
    if (this._state !== 'readable') return;
    this._state = 'closed';
    while (this._reads.length) this._reads.shift().resolve({ value: undefined, done: true });
    if (this._reader) this._reader._closedD.resolve();
  };
  ReadableStream.prototype._error = function (e) {
    if (this._state !== 'readable') return;
    this._state = 'errored'; this._err = e; this._queue = [];
    while (this._reads.length) this._reads.shift().reject(e);
    if (this._reader) { this._reader._closedD.reject(e); this._reader._closedD.promise.catch(function () {}); }
  };
  ReadableStream.prototype._read = function () {
    if (this._state === 'errored') return Promise.reject(this._err);
    if (this._queue.length) {
      var v = this._queue.shift();
      if (this._closeRequested && !this._queue.length) this._finishClose();
      else this._pullIfNeeded();
      return resolved({ value: v, done: false });
    }
    if (this._state === 'closed') return resolved({ value: undefined, done: true });
    var d = new Deferred(); this._reads.push(d); this._pullIfNeeded();
    return d.promise;
  };
  ReadableStream.prototype._cancel = function (reason) {
    if (this._state === 'closed') return resolved();
    if (this._state === 'errored') return Promise.reject(this._err);
    this._queue = []; this._closeRequested = true; this._finishClose();
    var c = this._src.cancel;
    try { return resolved(typeof c === 'function' ? c.call(this._src, reason) : undefined).then(function () {}); } catch (e) { return Promise.reject(e); }
  };
  Object.defineProperty(ReadableStream.prototype, 'locked', { configurable: true, get: function () { return !!this._reader; } });
  ReadableStream.prototype.getReader = function (opts) {
)JS",
LR"JS(    if (opts && opts.mode === 'byob') throw new TypeError("BYOB okuyucu desteklenmiyor");
    return new ReadableStreamDefaultReader(this);
  };
  ReadableStream.prototype.cancel = function (reason) {
    if (this._reader) return Promise.reject(new TypeError('Cannot cancel a locked stream'));
    return this._cancel(reason);
  };
  ReadableStream.prototype.tee = function () {
    var reader = this.getReader(), c1, c2, canceled = 0;
    function pull() {
      return reader.read().then(function (r) {
        if (r.done) { try { c1.close(); } catch (e) {} try { c2.close(); } catch (e) {} return; }
        try { c1.enqueue(r.value); } catch (e) {} try { c2.enqueue(r.value); } catch (e) {}
      });
    }
    var a = new ReadableStream({ start: function (c) { c1 = c; }, pull: pull, cancel: function (r) { if (++canceled === 2) return reader.cancel(r); } });
    var b = new ReadableStream({ start: function (c) { c2 = c; }, pull: pull, cancel: function (r) { if (++canceled === 2) return reader.cancel(r); } });
    return [a, b];
  };
  ReadableStream.prototype.pipeTo = function (dest, opts) {
    var reader = this.getReader(), writer = dest.getWriter();
    opts = opts || {};
    return new Promise(function (resolve, reject) {
      function step() {
        reader.read().then(function (r) {
          if (r.done) {
            reader.releaseLock();
            if (opts.preventClose) { writer.releaseLock(); resolve(); } else writer.close().then(resolve, reject);
            return;
          }
          writer.write(r.value).then(step, function (e) { reader.cancel(e); reject(e); });
        }, function (e) { if (!opts.preventAbort) writer.abort(e); reject(e); });
      }
      step();
    });
  };
  ReadableStream.prototype.pipeThrough = function (pair, opts) {
    this.pipeTo(pair.writable, opts).catch(function () {});
    return pair.readable;
  };
  ReadableStream.prototype.values = function (opts) {
    var reader = this.getReader(), keep = opts && opts.preventCancel;
    var it = {
      next: function () { return reader.read().then(function (r) { if (r.done) reader.releaseLock(); return r; }); },
      'return': function (v) { if (!keep) reader.cancel(v); reader.releaseLock(); return resolved({ value: v, done: true }); }
    };
    it[Symbol.asyncIterator] = function () { return it; };
    return it;
  };
  if (typeof Symbol !== 'undefined' && Symbol.asyncIterator) ReadableStream.prototype[Symbol.asyncIterator] = ReadableStream.prototype.values;
)JS",
LR"JS(  ReadableStream.from = function (iterable) {
    var it = iterable[Symbol.asyncIterator] ? iterable[Symbol.asyncIterator]() : iterable[Symbol.iterator]();
    return new ReadableStream({ pull: function (c) {
      return resolved(it.next()).then(function (r) { if (r.done) c.close(); else return resolved(r.value).then(function (v) { c.enqueue(v); }); });
    } });
  };

  function ReadableStreamDefaultReader(stream) {
    if (stream._reader) throw new TypeError('ReadableStreamDefaultReader constructor can only accept readable streams that are not yet locked to a reader');
    this._s = stream; stream._reader = this; this._closedD = new Deferred();
    if (stream._state === 'closed') this._closedD.resolve();
    else if (stream._state === 'errored') { this._closedD.reject(stream._err); this._closedD.promise.catch(function () {}); }
  }
  Object.defineProperty(ReadableStreamDefaultReader.prototype, 'closed', { configurable: true, get: function () { return this._closedD.promise; } });
  ReadableStreamDefaultReader.prototype.read = function () {
    if (!this._s) return Promise.reject(new TypeError('This readable stream reader has been released and cannot be used to read from its previous owner stream'));
    return this._s._read();
  };
  ReadableStreamDefaultReader.prototype.releaseLock = function () {
    if (!this._s) return;
    var s = this._s;
    while (s._reads.length) s._reads.shift().reject(new TypeError('Releasing reader'));
    s._reader = null; this._s = null;
  };
  ReadableStreamDefaultReader.prototype.cancel = function (r) { return this._s ? this._s._cancel(r) : Promise.reject(new TypeError('released')); };

  function WritableStreamDefaultController(s) { this._s = s; }
  WritableStreamDefaultController.prototype.error = function (e) { this._s._fail(e); };
  function WritableStream(sink) {
    sink = sink || {};
    this._sink = sink; this._state = 'writable'; this._writer = null; this._chain = resolved(); this._err = undefined;
    this._ctl = new WritableStreamDefaultController(this);
    var self = this;
    try { this._chain = resolved(typeof sink.start === 'function' ? sink.start.call(sink, this._ctl) : undefined); }
    catch (e) { this._state = 'errored'; this._err = e; }
    this._chain.catch(function (e) { self._fail(e); });
  }
  WritableStream.prototype._fail = function (e) { if (this._state === 'errored') return; this._state = 'errored'; this._err = e; };
  WritableStream.prototype._enqueue = function (fn) {
    var self = this;
)JS",
LR"JS(    var p = this._chain.then(function () { if (self._state === 'errored') throw self._err; return fn(); });
    this._chain = p.catch(function (e) { self._fail(e); });
    return p;
  };
  Object.defineProperty(WritableStream.prototype, 'locked', { configurable: true, get: function () { return !!this._writer; } });
  WritableStream.prototype.getWriter = function () { return new WritableStreamDefaultWriter(this); };
  WritableStream.prototype.close = function () { var s = this, k = s._sink; s._state = 'closing'; return s._enqueue(function () { return typeof k.close === 'function' ? k.close.call(k) : undefined; }).then(function () { s._state = 'closed'; }); };
  WritableStream.prototype.abort = function (r) { var k = this._sink; this._fail(r); return resolved(typeof k.abort === 'function' ? k.abort.call(k, r) : undefined).then(function () {}); };
  function WritableStreamDefaultWriter(s) {
    if (s._writer) throw new TypeError('WritableStream is locked');
    this._s = s; s._writer = this;
  }
  WritableStreamDefaultWriter.prototype.write = function (chunk) {
    var s = this._s, k = s._sink;
    if (s._state !== 'writable') return Promise.reject(s._err || new TypeError('stream is not writable'));
    return s._enqueue(function () { return typeof k.write === 'function' ? k.write.call(k, chunk, s._ctl) : undefined; });
  };
  WritableStreamDefaultWriter.prototype.close = function () { return this._s.close(); };
  WritableStreamDefaultWriter.prototype.abort = function (r) { return this._s.abort(r); };
  WritableStreamDefaultWriter.prototype.releaseLock = function () { if (this._s) { this._s._writer = null; this._s = null; } };
  Object.defineProperty(WritableStreamDefaultWriter.prototype, 'ready', { configurable: true, get: function () { return this._s ? this._s._chain : resolved(); } });
  Object.defineProperty(WritableStreamDefaultWriter.prototype, 'closed', { configurable: true, get: function () { var s = this._s; return s ? s._chain.then(function () { if (s._state === 'errored') throw s._err; }) : resolved(); } });
  Object.defineProperty(WritableStreamDefaultWriter.prototype, 'desiredSize', { configurable: true, get: function () { return 1; } });

  function TransformStream(tr) {
    tr = tr || {};
    var rc, self = this;
    this.readable = new ReadableStream({ start: function (c) { rc = c; } });
    var ctl = {
      enqueue: function (c) { rc.enqueue(c); },
      error: function (e) { rc.error(e); },
)JS",
LR"JS(      terminate: function () { try { rc.close(); } catch (e) {} },
      get desiredSize() { return rc.desiredSize; }
    };
    if (typeof tr.start === 'function') tr.start.call(tr, ctl);
    this.writable = new WritableStream({
      write: function (chunk) { return typeof tr.transform === 'function' ? tr.transform.call(tr, chunk, ctl) : ctl.enqueue(chunk); },
      close: function () { return resolved(typeof tr.flush === 'function' ? tr.flush.call(tr, ctl) : undefined).then(function () { try { rc.close(); } catch (e) {} }); },
      abort: function (r) { rc.error(r); }
    });
    void self;
  }

  function TextDecoderStream(label, opts) {
    var dec = new TextDecoder(label, opts);
    var ts = new TransformStream({
      transform: function (chunk, c) { var s = dec.decode(chunk, { stream: true }); if (s) c.enqueue(s); },
      flush: function (c) { var s = dec.decode(); if (s) c.enqueue(s); }
    });
    this.readable = ts.readable; this.writable = ts.writable; this.encoding = dec.encoding;
  }
  function TextEncoderStream() {
    var enc = new TextEncoder();
    var ts = new TransformStream({ transform: function (chunk, c) { c.enqueue(enc.encode(String(chunk))); } });
    this.readable = ts.readable; this.writable = ts.writable; this.encoding = 'utf-8';
  }

  g.ReadableStream = ReadableStream;
  g.ReadableStreamDefaultReader = ReadableStreamDefaultReader;
  g.ReadableStreamDefaultController = ReadableStreamDefaultController;
  g.WritableStream = WritableStream;
  g.WritableStreamDefaultWriter = WritableStreamDefaultWriter;
  g.TransformStream = TransformStream;
  g.TextDecoderStream = TextDecoderStream;
  g.TextEncoderStream = TextEncoderStream;
  g.ByteLengthQueuingStrategy = function (o) { this.highWaterMark = o && o.highWaterMark; this.size = function (c) { return c.byteLength; }; };
  g.CountQueuingStrategy = function (o) { this.highWaterMark = o && o.highWaterMark; this.size = function () { return 1; }; };

  // Response.body: govde tek parca halinde akistan okunur
  if (typeof Response !== 'undefined' && Response.prototype && !Object.getOwnPropertyDescriptor(Response.prototype, 'body')) {
    Object.defineProperty(Response.prototype, 'body', { configurable: true, get: function () {
      if (this._merBody) return this._merBody;
      var resp = this;
      this._merBody = new ReadableStream({
        start: function (c) {
)JS",
LR"JS(          return resp.arrayBuffer().then(function (b) { if (b.byteLength) c.enqueue(new Uint8Array(b)); c.close(); }, function (e) { c.error(e); });
        }
      });
      return this._merBody;
    } });
  }
})();

)JS",
};
// <<compat-prelude-baslangic>>
// --- Web uyumluluk paketi (kaynak: tests/js/compat_prelude.js; build/embed.py ile uretilir) ---
const wchar_t* const kCompatPreludeParts[] = {
LR"JS(// merOS Shield - web uyumluluk paketi (saf JS tamamlayicilar)
// js_dom.cpp kDomPreludeParts icine gomulur; bu dosya kaynak/test kopyasidir.
// Kural: yalnizca eksikse tanimla (yerel uygulama varsa ona dokunma).
(function () { try { (function () {
  'use strict';
  var g = globalThis;
  function def(o, k, v) { if (o && !(k in o)) Object.defineProperty(o, k, { value: v, writable: true, configurable: true }); }
  function acc(o, k, get, set) { if (o && !(k in o)) Object.defineProperty(o, k, { get: get, set: set, configurable: true }); }
  function ctor(name, fn) { if (typeof g[name] === 'undefined') Object.defineProperty(g, name, { value: fn, writable: true, configurable: true }); return g[name]; }

  // ---------------- ECMAScript 2023-2025 ----------------
  def(Object, 'groupBy', function (items, cb) {
    var r = Object.create(null), i = 0;
    for (var v of items) { var k = cb(v, i++); k = typeof k === 'symbol' ? k : String(k); (r[k] || (r[k] = [])).push(v); }
    return r;
  });
  def(Map, 'groupBy', function (items, cb) {
    var r = new Map(), i = 0;
    for (var v of items) { var k = cb(v, i++); if (!r.has(k)) r.set(k, []); r.get(k).push(v); }
    return r;
  });
  def(Array, 'fromAsync', async function (src, map, thisArg) {
    var out = [], i = 0;
    if (src != null && (typeof src[Symbol.asyncIterator] === 'function' || typeof src[Symbol.iterator] === 'function')) {
      for await (var v of src) out.push(map ? await map.call(thisArg, v, i++) : v);
    } else {
      var n = src.length >>> 0;
      for (; i < n; i++) { var w = await src[i]; out.push(map ? await map.call(thisArg, w, i) : w); }
    }
    return out;
  });
  def(String.prototype, 'isWellFormed', function () {
    var s = String(this);
    for (var i = 0; i < s.length; i++) {
      var c = s.charCodeAt(i);
      if (c >= 0xD800 && c <= 0xDBFF) { var d = s.charCodeAt(i + 1); if (d >= 0xDC00 && d <= 0xDFFF) { i++; continue; } return false; }
      if (c >= 0xDC00 && c <= 0xDFFF) return false;
    }
    return true;
  });
  def(String.prototype, 'toWellFormed', function () {
    var s = String(this), o = '';
    for (var i = 0; i < s.length; i++) {
      var c = s.charCodeAt(i);
      if (c >= 0xD800 && c <= 0xDBFF) { var d = s.charCodeAt(i + 1); if (d >= 0xDC00 && d <= 0xDFFF) { o += s[i] + s[i + 1]; i++; continue; } o += '�'; continue; }
      if (c >= 0xDC00 && c <= 0xDFFF) { o += '�'; continue; }
      o += s[i];
    }
    return o;
  });
  // Set yontemleri (ES2025)
  (function (SP) {
    function other(o) { if (o == null || typeof o.has !== 'function' || typeof o.keys !== 'function') throw new TypeError('Set-like object expected'); return o; }
    function keys(o) { var r = [], it = o.keys(), x; while (!(x = it.next()).done) r.push(x.value); return r; }
)JS",
LR"JS(    def(SP, 'union', function (o) { var r = new Set(this); keys(other(o)).forEach(function (v) { r.add(v); }); return r; });
    def(SP, 'intersection', function (o) { other(o); var r = new Set(); this.forEach(function (v) { if (o.has(v)) r.add(v); }); return r; });
    def(SP, 'difference', function (o) { other(o); var r = new Set(); this.forEach(function (v) { if (!o.has(v)) r.add(v); }); return r; });
    def(SP, 'symmetricDifference', function (o) { var self = this, r = new Set(this); keys(other(o)).forEach(function (v) { if (self.has(v)) r.delete(v); else r.add(v); }); return r; });
    def(SP, 'isSubsetOf', function (o) { other(o); var ok = true; this.forEach(function (v) { if (!o.has(v)) ok = false; }); return ok; });
    def(SP, 'isSupersetOf', function (o) { var self = this; return keys(other(o)).every(function (v) { return self.has(v); }); });
    def(SP, 'isDisjointFrom', function (o) { other(o); var ok = true; this.forEach(function (v) { if (o.has(v)) ok = false; }); return ok; });
  })(Set.prototype);
  // Iterator yardimcilari (ES2025): Iterator.from, map/filter/take/drop/flatMap/reduce/toArray/forEach/some/every/find
  (function () {
    var A1 = Object.getPrototypeOf([][Symbol.iterator]()), A2 = A1 && Object.getPrototypeOf(A1);
    var IP = A2 && A2 !== Object.prototype ? A2 : A1;
    if (!IP || IP === Object.prototype) return;
    var I = ctor('Iterator', function Iterator() { if (new.target === undefined || new.target === Iterator) throw new TypeError('Abstract class Iterator not directly constructable'); });
    if (I.prototype !== IP) { try { Object.defineProperty(I, 'prototype', { value: IP }); } catch (e) {} }
    def(IP, 'constructor', I);
    function wrap(next, ret) {
      var it = Object.create(IP);
      it.next = next;
      it['return'] = function (v) { if (ret) ret(); return { value: v, done: true }; };
      return it;
    }
    function closer(src) { return function () { if (typeof src['return'] === 'function') src['return'](); }; }
    def(IP, 'map', function (fn) { var s = this, i = 0; return wrap(function () { var r = s.next(); return r.done ? r : { value: fn(r.value, i++), done: false }; }, closer(s)); });
    def(IP, 'filter', function (fn) { var s = this, i = 0; return wrap(function () { for (;;) { var r = s.next(); if (r.done || fn(r.value, i++)) return r; } }, closer(s)); });
    def(IP, 'take', function (n) { var s = this, left = Number(n); return wrap(function () { if (left-- <= 0) { closer(s)(); return { value: undefined, done: true }; } return s.next(); }, closer(s)); });
    def(IP, 'drop', function (n) { var s = this, skip = Number(n); return wrap(function () { while (skip > 0) { skip--; var r0 = s.next(); if (r0.done) return r0; } return s.next(); }, closer(s)); });
)JS",
LR"JS(    def(IP, 'flatMap', function (fn) {
      var s = this, i = 0, inner = null;
      return wrap(function () {
        for (;;) {
          if (inner) { var r = inner.next(); if (!r.done) return r; inner = null; }
          var o = s.next(); if (o.done) return o;
          var m = fn(o.value, i++); inner = (typeof m === 'string' ? m : m)[Symbol.iterator]();
        }
      }, closer(s));
    });
    def(IP, 'reduce', function (fn, init) { var acc0 = init, i = 0, r; if (arguments.length < 2) { r = this.next(); if (r.done) throw new TypeError('Reduce of empty iterator with no initial value'); acc0 = r.value; i = 1; } while (!(r = this.next()).done) acc0 = fn(acc0, r.value, i++); return acc0; });
    def(IP, 'toArray', function () { var out = [], r; while (!(r = this.next()).done) out.push(r.value); return out; });
    def(IP, 'forEach', function (fn) { var r, i = 0; while (!(r = this.next()).done) fn(r.value, i++); });
    def(IP, 'some', function (fn) { var r, i = 0; while (!(r = this.next()).done) if (fn(r.value, i++)) { closer(this)(); return true; } return false; });
    def(IP, 'every', function (fn) { var r, i = 0; while (!(r = this.next()).done) if (!fn(r.value, i++)) { closer(this)(); return false; } return true; });
    def(IP, 'find', function (fn) { var r, i = 0; while (!(r = this.next()).done) if (fn(r.value, i++)) { closer(this)(); return r.value; } return undefined; });
    def(I, 'from', function (o) {
      var it = typeof o === 'string' || (o && typeof o[Symbol.iterator] === 'function') ? o[Symbol.iterator]() : o;
      if (it instanceof I) return it;
      return wrap(function () { return it.next(); }, function () { if (typeof it['return'] === 'function') it['return'](); });
    });
  })();
  if (typeof Promise.try !== 'function') def(Promise, 'try', function (fn) { var a = [].slice.call(arguments, 1); return new Promise(function (res) { res(fn.apply(undefined, a)); }); });
  def(g, 'reportError', function (e) {
    var ev = typeof ErrorEvent === 'function' ? new ErrorEvent('error', { error: e, message: e && e.message ? e.message : String(e) }) : new Event('error');
    if (!ev.error) { ev.error = e; ev.message = e && e.message ? e.message : String(e); }
    g.dispatchEvent(ev);
    if (!ev.defaultPrevented) console.error(e);
  });
  // Annex B: __defineGetter__ / __defineSetter__ / __lookupGetter__ / __lookupSetter__
  (function (OP) {
    function look(o, k, which) { for (var p = Object(o); p; p = Object.getPrototypeOf(p)) { var d = Object.getOwnPropertyDescriptor(p, k); if (d) return d[which]; } return undefined; }
    def(OP, '__defineGetter__', function (k, f) { Object.defineProperty(this, k, { get: f, enumerable: true, configurable: true }); });
)JS",
LR"JS(    def(OP, '__defineSetter__', function (k, f) { Object.defineProperty(this, k, { set: f, enumerable: true, configurable: true }); });
    def(OP, '__lookupGetter__', function (k) { return look(this, k, 'get'); });
    def(OP, '__lookupSetter__', function (k) { return look(this, k, 'set'); });
  })(Object.prototype);
  def(URL, 'canParse', function (u, b) { try { new URL(u, b); return true; } catch (e) { return false; } });
  def(URL, 'parse', function (u, b) { try { return new URL(u, b); } catch (e) { return null; } });

}).call(this); } catch (e) { try { console.error('[merOS uyumluluk paketi] bolum hatasi: ' + (e && e.stack || e)); } catch (x) {} } })();
// ---------------- Olay turleri ----------------
(function () { try { (function () {
  'use strict';
  var g = globalThis;
  function def(o, k, v) { if (o && !(k in o)) Object.defineProperty(o, k, { value: v, writable: true, configurable: true }); }
  function ctor(name, fn) { if (typeof g[name] === 'undefined') Object.defineProperty(g, name, { value: fn, writable: true, configurable: true }); return g[name]; }
  function evClass(name, Base, fields) {
    if (typeof g[name] !== 'undefined' || typeof Base !== 'function') return;
    var C = function (type, init) {
      var e = new Base(type, init);
      Object.setPrototypeOf(e, new.target ? new.target.prototype : C.prototype);
      init = init || {};
      for (var k in fields) e[k] = k in init ? init[k] : fields[k];
      return e;
    };
    Object.defineProperty(C, 'name', { value: name });
    C.prototype = Object.create(Base.prototype, { constructor: { value: C, writable: true, configurable: true } });
    Object.setPrototypeOf(C, Base);
    ctor(name, C);
  }
  evClass('WheelEvent', g.MouseEvent || g.Event, { deltaX: 0, deltaY: 0, deltaZ: 0, deltaMode: 0 });
  if (g.WheelEvent) { WheelEvent.DOM_DELTA_PIXEL = 0; WheelEvent.DOM_DELTA_LINE = 1; WheelEvent.DOM_DELTA_PAGE = 2; }
  evClass('PromiseRejectionEvent', g.Event, { promise: null, reason: undefined });
  evClass('TransitionEvent', g.Event, { propertyName: '', elapsedTime: 0, pseudoElement: '' });
  evClass('AnimationEvent', g.Event, { animationName: '', elapsedTime: 0, pseudoElement: '' });
  evClass('ClipboardEvent', g.Event, { clipboardData: null });
  evClass('DragEvent', g.MouseEvent || g.Event, { dataTransfer: null });
  evClass('CompositionEvent', g.Event, { data: '' });
  evClass('CloseEvent', g.Event, { code: 0, reason: '', wasClean: false });
  evClass('HashChangeEvent', g.Event, { oldURL: '', newURL: '' });
  evClass('PopStateEvent', g.Event, { state: null });
  evClass('PageTransitionEvent', g.Event, { persisted: false });
  evClass('StorageEvent', g.Event, { key: null, oldValue: null, newValue: null, url: '', storageArea: null });
)JS",
LR"JS(  evClass('ProgressEvent', g.Event, { lengthComputable: false, loaded: 0, total: 0 });
  evClass('SubmitEvent', g.Event, { submitter: null });
  evClass('BeforeUnloadEvent', g.Event, { returnValue: '' });
  evClass('SecurityPolicyViolationEvent', g.Event, { blockedURI: '', violatedDirective: '' });

}).call(this); } catch (e) { try { console.error('[merOS uyumluluk paketi] bolum hatasi: ' + (e && e.stack || e)); } catch (x) {} } })();
// ---------------- Geometri ----------------
(function () { try { (function () {
  'use strict';
  var g = globalThis;
  function def(o, k, v) { if (o && !(k in o)) Object.defineProperty(o, k, { value: v, writable: true, configurable: true }); }
  function ctor(name, fn) { if (typeof g[name] === 'undefined') Object.defineProperty(g, name, { value: fn, writable: true, configurable: true }); return g[name]; }
  if (typeof g.DOMRectReadOnly === 'undefined') {
    var DRR = function DOMRectReadOnly(x, y, w, h) { this.x = +x || 0; this.y = +y || 0; this.width = +w || 0; this.height = +h || 0; };
    ['top', 'left', 'right', 'bottom'].forEach(function (k) {
      Object.defineProperty(DRR.prototype, k, { configurable: true, get: function () {
        return k === 'top' ? Math.min(this.y, this.y + this.height) : k === 'left' ? Math.min(this.x, this.x + this.width)
          : k === 'right' ? Math.max(this.x, this.x + this.width) : Math.max(this.y, this.y + this.height); } });
    });
    DRR.prototype.toJSON = function () { return { x: this.x, y: this.y, width: this.width, height: this.height, top: this.top, right: this.right, bottom: this.bottom, left: this.left }; };
    DRR.fromRect = function (r) { r = r || {}; return new this(r.x, r.y, r.width, r.height); };
    ctor('DOMRectReadOnly', DRR);
    var DR = function DOMRect(x, y, w, h) { DRR.call(this, x, y, w, h); };
    DR.prototype = Object.create(DRR.prototype, { constructor: { value: DR, writable: true, configurable: true } });
    DR.fromRect = DRR.fromRect;
    ctor('DOMRect', DR);
    var DP = function DOMPoint(x, y, z, w) { this.x = +x || 0; this.y = +y || 0; this.z = +z || 0; this.w = w === undefined ? 1 : +w; };
    DP.fromPoint = function (p) { p = p || {}; return new DP(p.x, p.y, p.z, p.w); };
    DP.prototype.toJSON = function () { return { x: this.x, y: this.y, z: this.z, w: this.w }; };
    ctor('DOMPoint', DP); ctor('DOMPointReadOnly', DP);
  }
  if (typeof g.ImageData === 'undefined') {
    ctor('ImageData', function ImageData(a, b, c) {
      if (typeof a === 'number') { this.width = a; this.height = b; this.data = new Uint8ClampedArray(a * b * 4); }
      else { this.data = a; this.width = b; this.height = c === undefined ? a.length / 4 / b : c; }
      this.colorSpace = 'srgb';
    });
  }
)JS",
LR"JS(}).call(this); } catch (e) { try { console.error('[merOS uyumluluk paketi] bolum hatasi: ' + (e && e.stack || e)); } catch (x) {} } })();
// ---------------- DOM tamamlayicilari ----------------
(function () { try { (function () {
  'use strict';
  var g = globalThis;
  if (!g.document || typeof Element === 'undefined') return;
  var EP = Element.prototype;
  function def(o, k, v) { if (o && !(k in o)) Object.defineProperty(o, k, { value: v, writable: true, configurable: true }); }
  function acc(o, k, get, set) { if (o && !(k in o)) Object.defineProperty(o, k, { get: get, set: set, configurable: true }); }
  function ctor(name, fn) { if (typeof g[name] === 'undefined') Object.defineProperty(g, name, { value: fn, writable: true, configurable: true }); return g[name]; }
  function P(name) { return g[name] && g[name].prototype; }
  function copy(from, to, keys) { keys.forEach(function (k) { var d = Object.getOwnPropertyDescriptor(from, k); if (d && to && !Object.prototype.hasOwnProperty.call(to, k)) Object.defineProperty(to, k, d); }); }
  // Form ogelerinde 'value' ozelligi kendi prototipinde de bulunsun (React/test kutuphaneleri descriptor okur)
  copy(EP, P('HTMLInputElement'), ['value', 'checked', 'defaultValue', 'type', 'name', 'disabled']);
  copy(EP, P('HTMLTextAreaElement'), ['value', 'defaultValue', 'name', 'disabled']);
  copy(EP, P('HTMLSelectElement'), ['value', 'name', 'disabled']);

  // <a> / <area>: URL parcalari (HTMLHyperlinkElementUtils)
  ['HTMLAnchorElement', 'HTMLAreaElement'].forEach(function (cn) {
    var pr = P(cn); if (!pr) return;
    function u(el) { try { return new URL(el.href); } catch (e) { return null; } }
    ['protocol', 'host', 'hostname', 'port', 'pathname', 'search', 'hash', 'username', 'password', 'origin'].forEach(function (k) {
      acc(pr, k, function () { var x = u(this); return x ? (x[k] === undefined ? '' : x[k]) : ''; },
        k === 'origin' ? undefined : function (v) {
          var x = u(this); if (!x) return;
          var q = { protocol: x.protocol, username: x.username || '', password: x.password || '', hostname: x.hostname, port: x.port, pathname: x.pathname, search: x.search, hash: x.hash };
          v = String(v);
          if (k === 'protocol') q.protocol = v.replace(/:?$/, ':');
          else if (k === 'host') { var hp = v.split(':'); q.hostname = hp[0]; q.port = hp[1] || ''; }
          else if (k === 'pathname') q.pathname = v.charAt(0) === '/' ? v : '/' + v;
          else if (k === 'search') q.search = v === '' || v === '?' ? '' : (v.charAt(0) === '?' ? v : '?' + v);
          else if (k === 'hash') q.hash = v === '' || v === '#' ? '' : (v.charAt(0) === '#' ? v : '#' + v);
          else q[k] = v;
)JS",
LR"JS(          var auth = q.username ? q.username + (q.password ? ':' + q.password : '') + '@' : '';
          this.setAttribute('href', q.protocol + '//' + auth + q.hostname + (q.port ? ':' + q.port : '') + q.pathname + q.search + q.hash);
        });
    });
    def(pr, 'toString', function () { return this.href; });
    acc(pr, 'target', function () { return this.getAttribute('target') || ''; }, function (v) { this.setAttribute('target', v); });
    acc(pr, 'rel', function () { return this.getAttribute('rel') || ''; }, function (v) { this.setAttribute('rel', v); });
    acc(pr, 'download', function () { return this.getAttribute('download') || ''; }, function (v) { this.setAttribute('download', v); });
  });

  // Yansitilan (reflected) basit nitelikler
  function strAttr(o, prop, attr) { acc(o, prop, function () { var v = this.getAttribute(attr); return v === null ? '' : v; }, function (v) { this.setAttribute(attr, String(v)); }); }
  function boolAttr(o, prop, attr) { acc(o, prop, function () { return this.hasAttribute(attr); }, function (v) { if (v) this.setAttribute(attr, ''); else this.removeAttribute(attr); }); }
  strAttr(EP, 'accessKey', 'accesskey');
  // Ogeye ozgu yansitilan nitelikler (yoksa): link.rel/media yansimazsa JS ile eklenen CSS hic yuklenmez
  // (Vite/webpack CSS parcalari, loadCSS, onload="this.media='all'")
  (function () {
    var R = [
      ['HTMLLinkElement', ['rel', 'media', 'as', 'type', 'integrity', 'hreflang', 'sizes', 'imageSizes:imagesizes', 'imageSrcset:imagesrcset', 'fetchPriority:fetchpriority', 'referrerPolicy:referrerpolicy', 'crossOrigin:crossorigin'], ['disabled']],
      ['HTMLStyleElement', ['media', 'type'], ['disabled']],
      ['HTMLScriptElement', ['type', 'integrity', 'charset', 'fetchPriority:fetchpriority', 'referrerPolicy:referrerpolicy', 'crossOrigin:crossorigin'], ['noModule:nomodule', 'defer']],
      ['HTMLImageElement', ['alt', 'srcset', 'sizes', 'loading', 'decoding', 'useMap:usemap', 'fetchPriority:fetchpriority', 'referrerPolicy:referrerpolicy', 'crossOrigin:crossorigin'], ['isMap:ismap']],
      ['HTMLSourceElement', ['srcset', 'sizes', 'media', 'type'], []],
      ['HTMLMetaElement', ['name', 'content', 'httpEquiv:http-equiv', 'charset', 'media'], []],
      ['HTMLIFrameElement', ['name', 'allow', 'loading', 'referrerPolicy:referrerpolicy', 'srcdoc', 'width', 'height'], ['allowFullscreen:allowfullscreen']],
      ['HTMLAnchorElement', ['hreflang', 'type', 'referrerPolicy:referrerpolicy', 'ping'], []],
      ['HTMLButtonElement', ['formAction:formaction', 'formMethod:formmethod', 'formTarget:formtarget'], ['formNoValidate:formnovalidate']],
      ['HTMLVideoElement', ['poster', 'preload'], ['playsInline:playsinline']],
      ['HTMLMediaElement', ['preload'], []],
)JS",
LR"JS(      ['HTMLTableCellElement', ['headers', 'abbr', 'scope'], []],
      ['HTMLLabelElement', ['htmlFor:for'], []],
      ['HTMLOutputElement', ['htmlFor:for'], []]
    ];
    R.forEach(function (r) {
      var pr = P(r[0]);
      if (!pr) return;
      var has = function (n) { for (var o = pr; o && o !== EP; o = Object.getPrototypeOf(o)) if (Object.getOwnPropertyDescriptor(o, n)) return true; return false; };
      r[1].forEach(function (s) { var a = s.split(':'), prop = a[0], attr = a[1] || a[0]; if (!has(prop)) strAttr(pr, prop, attr); });
      r[2].forEach(function (s) { var a = s.split(':'), prop = a[0], attr = a[1] || a[0].toLowerCase(); if (!has(prop)) boolAttr(pr, prop, attr); });
    });
  })();
  boolAttr(EP, 'autofocus', 'autofocus');
  acc(EP, 'draggable', function () { var v = this.getAttribute('draggable'); return v === 'true' || (v === null && (this.localName === 'img' || (this.localName === 'a' && this.hasAttribute('href')))); }, function (v) { this.setAttribute('draggable', v ? 'true' : 'false'); });
  acc(EP, 'spellcheck', function () { return this.getAttribute('spellcheck') !== 'false'; }, function (v) { this.setAttribute('spellcheck', v ? 'true' : 'false'); });
  acc(EP, 'translate', function () { return this.getAttribute('translate') !== 'no'; }, function (v) { this.setAttribute('translate', v ? 'yes' : 'no'); });
  acc(EP, 'role', function () { return this.getAttribute('role'); }, function (v) { if (v === null) this.removeAttribute('role'); else this.setAttribute('role', v); });
  ['Atomic', 'AutoComplete', 'Busy', 'Checked', 'ColCount', 'ColIndex', 'ColSpan', 'Current', 'Description', 'Disabled', 'Expanded', 'HasPopup', 'Hidden',
   'KeyShortcuts', 'Label', 'Level', 'Live', 'Modal', 'MultiLine', 'MultiSelectable', 'Orientation', 'Placeholder', 'PosInSet', 'Pressed', 'ReadOnly',
   'Required', 'RoleDescription', 'RowCount', 'RowIndex', 'RowSpan', 'Selected', 'SetSize', 'Sort', 'ValueMax', 'ValueMin', 'ValueNow', 'ValueText'].forEach(function (n) {
    var a = 'aria-' + n.toLowerCase();
    acc(EP, 'aria' + n, function () { return this.getAttribute(a); }, function (v) { if (v === null || v === undefined) this.removeAttribute(a); else this.setAttribute(a, String(v)); });
  });
  def(EP, 'checkVisibility', function () {
    for (var e = this; e && e.nodeType === 1; e = e.parentElement) {
      if (e.hidden) return false;
      var cs = getComputedStyle(e);
      if (cs && cs.display === 'none') return false;
    }
    return this.isConnected;
  });
  // popover
  def(EP, 'showPopover', function () { this.setAttribute('data-popover-open', ''); this.style.display = 'block'; this.dispatchEvent(new Event('toggle')); });
)JS",
LR"JS(  def(EP, 'hidePopover', function () { this.removeAttribute('data-popover-open'); this.style.display = ''; this.dispatchEvent(new Event('toggle')); });
  def(EP, 'togglePopover', function (f) { var open = this.hasAttribute('data-popover-open'); if (f === undefined ? !open : f) this.showPopover(); else this.hidePopover(); return !open; });
  // <dialog>
  var DLG = P('HTMLDialogElement');
  if (DLG) {
    boolAttr(DLG, 'open', 'open');
    def(DLG, 'returnValue', '');
    def(DLG, 'show', function () { this.setAttribute('open', ''); });
    def(DLG, 'showModal', function () { this.setAttribute('open', ''); this.setAttribute('data-modal', ''); });
    def(DLG, 'close', function (rv) {
      if (!this.hasAttribute('open')) return;
      if (rv !== undefined) this.returnValue = String(rv);
      this.removeAttribute('open'); this.removeAttribute('data-modal');
      this.dispatchEvent(new Event('close'));
    });
    def(DLG, 'requestClose', function (rv) { var e = new Event('cancel', { cancelable: true }); if (this.dispatchEvent(e)) this.close(rv); });
  }
  var DET = P('HTMLDetailsElement');
  if (DET) boolAttr(DET, 'open', 'open');

  // <input> / <textarea> / <select> ek API'leri
  [P('HTMLInputElement'), P('HTMLTextAreaElement')].forEach(function (pr) {
    if (!pr) return;
    acc(pr, 'selectionStart', function () { return this._selS === undefined ? String(this.value).length : Math.min(this._selS, String(this.value).length); }, function (v) { this._selS = v >>> 0; });
    acc(pr, 'selectionEnd', function () { return this._selE === undefined ? String(this.value).length : Math.min(this._selE, String(this.value).length); }, function (v) { this._selE = v >>> 0; });
    def(pr, 'selectionDirection', 'none');
    Object.defineProperty(pr, 'setSelectionRange', { writable: true, configurable: true, value: function (s, e, d) { this._selS = s >>> 0; this._selE = e >>> 0; this.selectionDirection = d || 'none'; } });
    def(pr, 'setRangeText', function (r, s, e) { var v = String(this.value); s = s === undefined ? this.selectionStart : s; e = e === undefined ? this.selectionEnd : e; this.value = v.slice(0, s) + r + v.slice(e); });
    Object.defineProperty(pr, 'select', { writable: true, configurable: true, value: function () { this._selS = 0; this._selE = String(this.value).length; this.dispatchEvent(new Event('select')); } });
    strAttr(pr, 'placeholder', 'placeholder');
    boolAttr(pr, 'readOnly', 'readonly');
    boolAttr(pr, 'required', 'required');
    acc(pr, 'maxLength', function () { var v = this.getAttribute('maxlength'); return v === null ? -1 : parseInt(v, 10); }, function (v) { this.setAttribute('maxlength', String(v)); });
  });
)JS",
LR"JS(  var FORM_CTRL = [P('HTMLInputElement'), P('HTMLTextAreaElement'), P('HTMLSelectElement'), P('HTMLButtonElement'), P('HTMLFieldSetElement'), P('HTMLOutputElement')];
  function validity(el) {
    var v = el.value === undefined ? '' : String(el.value), t = (el.getAttribute('type') || '').toLowerCase();
    var st = { valueMissing: false, typeMismatch: false, patternMismatch: false, tooLong: false, tooShort: false, rangeUnderflow: false,
      rangeOverflow: false, stepMismatch: false, badInput: false, customError: !!el._customValidity, valid: true };
    if (el.hasAttribute('required') && (t === 'checkbox' || t === 'radio' ? !el.checked : v === '')) st.valueMissing = true;
    if (v !== '') {
      if (t === 'email' && !/^[^\s@]+@[^\s@]+$/.test(v)) st.typeMismatch = true;
      if (t === 'url') { try { new URL(v); } catch (e) { st.typeMismatch = true; } }
      var pat = el.getAttribute('pattern');
      if (pat) { try { if (!new RegExp('^(?:' + pat + ')$', 'u').test(v)) st.patternMismatch = true; } catch (e) {} }
      var mx = el.getAttribute('maxlength'), mn = el.getAttribute('minlength');
      if (mx !== null && v.length > +mx) st.tooLong = true;
      if (mn !== null && v.length < +mn) st.tooShort = true;
      if (t === 'number' || t === 'range') {
        var n = +v;
        if (isNaN(n)) st.badInput = true;
        if (el.hasAttribute('min') && n < +el.getAttribute('min')) st.rangeUnderflow = true;
        if (el.hasAttribute('max') && n > +el.getAttribute('max')) st.rangeOverflow = true;
      }
    }
    for (var k in st) if (k !== 'valid' && st[k]) st.valid = false;
    return st;
  }
  function fdef(o, k, v) { if (o) Object.defineProperty(o, k, { value: v, writable: true, configurable: true }); }
  FORM_CTRL.forEach(function (pr) {
    if (!pr) return;
    acc(pr, 'validity', function () { return validity(this); });
    acc(pr, 'validationMessage', function () { return this._customValidity || (validity(this).valid ? '' : 'Lütfen bu alanı doldurun.'); });
    acc(pr, 'willValidate', function () { return !this.disabled && !this.hasAttribute('readonly') && this.type !== 'hidden'; });
    fdef(pr, 'setCustomValidity', function (m) { this._customValidity = String(m); });
    fdef(pr, 'checkValidity', function () { var ok = validity(this).valid; if (!ok) this.dispatchEvent(new Event('invalid', { cancelable: true })); return ok; });
    fdef(pr, 'reportValidity', function () { return this.checkValidity(); });
    acc(pr, 'form', function () { var id = this.getAttribute('form'); if (id) return document.getElementById(id); return this.closest ? this.closest('form') : null; });
    acc(pr, 'labels', function () {
      var out = [], id = this.id, self = this;
)JS",
LR"JS(      if (id) document.querySelectorAll('label[for]').forEach(function (l) { if (l.getAttribute('for') === id) out.push(l); });
      var p = this.closest && this.closest('label'); if (p && out.indexOf(p) < 0) out.push(p);
      return out;
    });
  });
  var IP = P('HTMLInputElement');
  if (IP) {
    acc(IP, 'valueAsNumber', function () { var t = this.type; if (t === 'date' || t === 'datetime-local' || t === 'month' || t === 'time') { var d = this.valueAsDate; return d ? d.getTime() : NaN; } return this.value === '' ? NaN : +this.value; },
      function (n) { this.value = isNaN(n) ? '' : String(n); });
    acc(IP, 'valueAsDate', function () { var t = this.type, v = this.value; if (!v) return null; if (t === 'date') return new Date(v + 'T00:00:00Z'); if (t === 'datetime-local') return new Date(v + 'Z'); return null; },
      function (d) { this.value = d ? d.toISOString().slice(0, 10) : ''; });
    acc(IP, 'files', function () { return this.type === 'file' ? (this._files || Object.assign([], { item: function (i) { return this[i] || null; } })) : null; }, function (f) { this._files = f; });
    boolAttr(IP, 'multiple', 'multiple');
    acc(IP, 'indeterminate', function () { return !!this._ind; }, function (v) { this._ind = !!v; });
    strAttr(IP, 'min', 'min'); strAttr(IP, 'max', 'max'); strAttr(IP, 'step', 'step'); strAttr(IP, 'pattern', 'pattern'); strAttr(IP, 'accept', 'accept'); strAttr(IP, 'autocomplete', 'autocomplete');
    def(IP, 'stepUp', function (n) { this.valueAsNumber = (this.valueAsNumber || 0) + (+(this.step) || 1) * (n === undefined ? 1 : n); });
    def(IP, 'stepDown', function (n) { this.valueAsNumber = (this.valueAsNumber || 0) - (+(this.step) || 1) * (n === undefined ? 1 : n); });
    def(IP, 'showPicker', function () {});
  }
  var FP = P('HTMLFormElement');
  if (FP) {
    Object.defineProperty(FP, 'checkValidity', { writable: true, configurable: true, value: function () { var ok = true; this.querySelectorAll('input,select,textarea').forEach(function (e) { if (e.checkValidity && !e.checkValidity()) ok = false; }); return ok; } });
    Object.defineProperty(FP, 'reportValidity', { writable: true, configurable: true, value: function () { return this.checkValidity(); } });
    def(FP, 'requestSubmit', function (sub) {
      if (!this.hasAttribute('novalidate') && !this.checkValidity()) return;
      var e = typeof SubmitEvent === 'function' ? new SubmitEvent('submit', { bubbles: true, cancelable: true, submitter: sub || null }) : new Event('submit', { bubbles: true, cancelable: true });
      if (this.dispatchEvent(e)) this.submit();
    });
)JS",
LR"JS(    acc(FP, 'elements', function () { var l = this.querySelectorAll('input,select,textarea,button,fieldset,output,object'); var a = Array.prototype.slice.call(l); a.namedItem = function (n) { for (var i = 0; i < a.length; i++) if (a[i].name === n || a[i].id === n) return a[i]; return null; }; a.forEach(function (e) { if (e.name && !(e.name in a)) a[e.name] = e; }); return a; });
    acc(FP, 'length', function () { return this.elements.length; });
    strAttr(FP, 'method', 'method'); strAttr(FP, 'enctype', 'enctype'); strAttr(FP, 'target', 'target');
    acc(FP, 'action', function () { var a = this.getAttribute('action'); try { return new URL(a === null ? '' : a, document.baseURI || location.href).href; } catch (e) { return location.href; } }, function (v) { this.setAttribute('action', v); });
  }
  var SP2 = P('HTMLSelectElement');
  if (SP2) {
    acc(SP2, 'options', function () { var a = Array.prototype.slice.call(this.querySelectorAll('option')); var sel = this; a.add = function (o, b) { sel.add(o, b); }; a.remove = function (i) { sel.remove(i); }; a.item = function (i) { return a[i] || null; }; a.namedItem = function (n) { return a.filter(function (o) { return o.id === n || o.getAttribute('name') === n; })[0] || null; }; Object.defineProperty(a, 'selectedIndex', { get: function () { return sel.selectedIndex; } }); return a; });
    acc(SP2, 'selectedOptions', function () { return Array.prototype.filter.call(this.querySelectorAll('option'), function (o) { return o.selected; }); });
    def(SP2, 'add', function (o, before) { var ref = typeof before === 'number' ? this.options[before] : before; if (ref) ref.parentNode.insertBefore(o, ref); else this.appendChild(o); });
    def(SP2, 'item', function (i) { return this.options[i] || null; });
    acc(SP2, 'length', function () { return this.querySelectorAll('option').length; });
    boolAttr(SP2, 'multiple', 'multiple');
  }
  var OP = P('HTMLOptionElement');
  if (OP) {
    acc(OP, 'index', function () { var s = this.closest && this.closest('select'); return s ? Array.prototype.indexOf.call(s.querySelectorAll('option'), this) : 0; });
    acc(OP, 'label', function () { return this.getAttribute('label') || this.textContent; }, function (v) { this.setAttribute('label', v); });
    boolAttr(OP, 'defaultSelected', 'selected');
    acc(OP, 'selected', function () {
      var s = this.closest && this.closest('select');
      if (s && !s.multiple) return s.value === this.value && Array.prototype.filter.call(s.querySelectorAll('option'), function (o) { return o.value === s.value; })[0] === this;
      return this.hasAttribute('selected');
    }, function (v) {
      var s = this.closest && this.closest('select');
)JS",
LR"JS(      if (v && s && !s.multiple) { s.querySelectorAll('option').forEach(function (o) { o.removeAttribute('selected'); }); s.value = this.value; }
      if (v) this.setAttribute('selected', ''); else this.removeAttribute('selected');
    });
  }
  if (typeof g.Option === 'undefined') {
    var Opt = function Option(text, value, defSel, sel) {
      var o = document.createElement('option');
      if (text !== undefined) o.textContent = String(text);
      if (value !== undefined) o.setAttribute('value', String(value));
      if (defSel) o.setAttribute('selected', '');
      if (sel) o.selected = true;
      return o;
    };
    Opt.prototype = P('HTMLOptionElement') || EP;
    ctor('Option', Opt);
  }
  var IMG = P('HTMLImageElement');
  if (IMG) {
    acc(IMG, 'complete', function () { return true; });
    acc(IMG, 'currentSrc', function () { return this.src; });
    strAttr(IMG, 'alt', 'alt'); strAttr(IMG, 'srcset', 'srcset'); strAttr(IMG, 'sizes', 'sizes'); strAttr(IMG, 'loading', 'loading'); strAttr(IMG, 'decoding', 'decoding');
    acc(IMG, 'crossOrigin', function () { return this.getAttribute('crossorigin'); }, function (v) { if (v === null) this.removeAttribute('crossorigin'); else this.setAttribute('crossorigin', v); });
    def(IMG, 'decode', function () { return Promise.resolve(); });
  }
}).call(this); } catch (e) { try { console.error('[merOS uyumluluk paketi] bolum hatasi: ' + (e && e.stack || e)); } catch (x) {} } })();
// ---------------- FormData, File, FileReader, DOMParser, XMLSerializer ----------------
(function () { try { (function () {
  'use strict';
  var NATIVE_ON = (function () { try { var t = new EventTarget(), n = 0; t.onmerx = function () { n++; }; t.dispatchEvent(new Event('merx')); return n > 0; } catch (e) { return false; } })();   // yerel dispatchEvent on<olay>'i kendisi cagiriyor mu
  var g = globalThis;
  function ctor(name, fn) { if (typeof g[name] === 'undefined') Object.defineProperty(g, name, { value: fn, writable: true, configurable: true }); return g[name]; }
  var hasBlob = typeof Blob === 'function';
  // File
  if (hasBlob && typeof g.File === 'undefined') {
    var F = function File(bits, name, opts) {
      if (!(this instanceof F) && new.target === undefined) throw new TypeError("Failed to construct 'File': Please use the 'new' operator");
      var b = new Blob(bits || [], opts || {});
      Object.setPrototypeOf(b, F.prototype);
      b.name = String(name);
      b.lastModified = opts && opts.lastModified !== undefined ? +opts.lastModified : Date.now();
      b.webkitRelativePath = '';
      return b;
    };
    F.prototype = Object.create(Blob.prototype, { constructor: { value: F, writable: true, configurable: true } });
)JS",
LR"JS(    Object.defineProperty(F.prototype, Symbol.toStringTag, { value: 'File', configurable: true });
    ctor('File', F);
  }
  // FileReader
  if (hasBlob && typeof g.FileReader === 'undefined') {
    var FR = function FileReader() {
      var t = new EventTarget(); Object.setPrototypeOf(t, FR.prototype);
      t.readyState = 0; t.result = null; t.error = null;
      ['onload', 'onloadstart', 'onloadend', 'onprogress', 'onerror', 'onabort'].forEach(function (k) { t[k] = null; });
      return t;
    };
    FR.prototype = Object.create(EventTarget.prototype, { constructor: { value: FR, writable: true, configurable: true } });
    FR.EMPTY = 0; FR.LOADING = 1; FR.DONE = 2;
    function fire(r, type) { var e = typeof ProgressEvent === 'function' ? new ProgressEvent(type) : new Event(type); r.dispatchEvent(e); if (!NATIVE_ON && typeof r['on' + type] === 'function') r['on' + type](e); }
    function run(r, blob, conv) {
      r.readyState = 1; r._abort = false;
      fire(r, 'loadstart');
      blob.arrayBuffer().then(function (buf) {
        if (r._abort) return;
        r.result = conv(buf); r.readyState = 2;
        fire(r, 'load'); fire(r, 'loadend');
      }, function (err) { r.error = err; r.readyState = 2; fire(r, 'error'); fire(r, 'loadend'); });
    }
    FR.prototype.readAsArrayBuffer = function (b) { run(this, b, function (buf) { return buf; }); };
    FR.prototype.readAsText = function (b, enc) { run(this, b, function (buf) { return new TextDecoder(enc || 'utf-8').decode(buf); }); };
    FR.prototype.readAsBinaryString = function (b) { run(this, b, function (buf) { var u = new Uint8Array(buf), s = ''; for (var i = 0; i < u.length; i++) s += String.fromCharCode(u[i]); return s; }); };
    FR.prototype.readAsDataURL = function (b) {
      var type = b.type || 'application/octet-stream';
      run(this, b, function (buf) { var u = new Uint8Array(buf), s = ''; for (var i = 0; i < u.length; i += 8192) s += String.fromCharCode.apply(null, u.subarray(i, i + 8192)); return 'data:' + type + ';base64,' + btoa(s); });
    };
    FR.prototype.abort = function () { this._abort = true; this.readyState = 2; fire(this, 'abort'); fire(this, 'loadend'); };
    ctor('FileReader', FR);
  }
  // FormData
  if (typeof g.FormData === 'undefined') {
    var FD = function FormData(form, submitter) {
      if (!(this instanceof FD)) throw new TypeError("Failed to construct 'FormData': Please use the 'new' operator");
      Object.defineProperty(this, '_e', { value: [], writable: true });
      if (form) {
        if (typeof form.querySelectorAll !== 'function') throw new TypeError("Failed to construct 'FormData': parameter 1 is not of type 'HTMLFormElement'.");
        var self = this;
)JS",
LR"JS(        form.querySelectorAll('input,select,textarea,button').forEach(function (el) {
          var name = el.getAttribute('name');
          if (!name || el.disabled || (el.closest && el.closest('fieldset[disabled]'))) return;
          var tag = el.localName, type = (el.getAttribute('type') || '').toLowerCase();
          if (tag === 'button' || type === 'submit' || type === 'button' || type === 'reset' || type === 'image') { if (el !== submitter) return; }
          if ((type === 'checkbox' || type === 'radio') && !el.checked) return;
          if (type === 'file') { var fl = el.files || []; if (!fl.length && typeof File === 'function') self.append(name, new File([], '', { type: 'application/octet-stream' })); for (var i = 0; i < fl.length; i++) self.append(name, fl[i]); return; }
          if (tag === 'select') {
            var opts = el.querySelectorAll('option'), any = false;
            opts.forEach(function (o) { if (o.selected) { self.append(name, o.value); any = true; } });
            if (!any && !el.multiple && opts.length) self.append(name, opts[0].value);
            return;
          }
          self.append(name, (type === 'checkbox' || type === 'radio') && !el.hasAttribute('value') ? 'on' : el.value);
        });
      }
    };
    function norm(v, fn) {
      if (hasBlob && v instanceof Blob) { if (typeof File === 'function' && !(v instanceof File)) return new File([v], fn === undefined ? 'blob' : fn, { type: v.type }); if (fn !== undefined && typeof File === 'function') return new File([v], fn, { type: v.type }); return v; }
      return String(v);
    }
    FD.prototype.append = function (n, v, fn) { this._e.push([String(n), norm(v, fn)]); };
    FD.prototype.set = function (n, v, fn) { n = String(n); var e = this._e, i = 0, done = false; var nv = norm(v, fn); this._e = e.filter(function (x) { if (x[0] !== n) return true; if (!done) { x[1] = nv; done = true; return true; } return false; }); if (!done) this._e.push([n, nv]); };
    FD.prototype.get = function (n) { n = String(n); for (var i = 0; i < this._e.length; i++) if (this._e[i][0] === n) return this._e[i][1]; return null; };
    FD.prototype.getAll = function (n) { n = String(n); return this._e.filter(function (x) { return x[0] === n; }).map(function (x) { return x[1]; }); };
    FD.prototype.has = function (n) { n = String(n); return this._e.some(function (x) { return x[0] === n; }); };
    FD.prototype['delete'] = function (n) { n = String(n); this._e = this._e.filter(function (x) { return x[0] !== n; }); };
    FD.prototype.entries = function () { return this._e.map(function (x) { return [x[0], x[1]]; })[Symbol.iterator](); };
    FD.prototype.keys = function () { return this._e.map(function (x) { return x[0]; })[Symbol.iterator](); };
)JS",
LR"JS(    FD.prototype.values = function () { return this._e.map(function (x) { return x[1]; })[Symbol.iterator](); };
    FD.prototype.forEach = function (cb, t) { var self = this; this._e.slice().forEach(function (x) { cb.call(t, x[1], x[0], self); }); };
    FD.prototype[Symbol.iterator] = FD.prototype.entries;
    Object.defineProperty(FD.prototype, Symbol.toStringTag, { value: 'FormData', configurable: true });
    // fetch / XHR icin cok parcali govde (yerel taraf \x02multipart'i cagirir)
    Object.defineProperty(FD.prototype, '\u0002multipart', { value: function () {
      var b = '----merOSFormBoundary' + Math.random().toString(36).slice(2) + Date.now().toString(36), parts = [];
      function esc(s) { return String(s).replace(/\r/g, '%0D').replace(/\n/g, '%0A').replace(/"/g, '%22'); }
      this._e.forEach(function (x) {
        if (hasBlob && x[1] instanceof Blob) {
          parts.push('--' + b + '\r\nContent-Disposition: form-data; name="' + esc(x[0]) + '"; filename="' + esc(x[1].name || 'blob') + '"\r\nContent-Type: ' + (x[1].type || 'application/octet-stream') + '\r\n\r\n', x[1], '\r\n');
        } else {
          parts.push('--' + b + '\r\nContent-Disposition: form-data; name="' + esc(x[0]) + '"\r\n\r\n' + String(x[1]).replace(/\r?\n|\r/g, '\r\n') + '\r\n');
        }
      });
      parts.push('--' + b + '--\r\n');
      return { blob: new Blob(parts), type: 'multipart/form-data; boundary=' + b };
    } });
    ctor('FormData', FD);
  }
  // DOMParser / XMLSerializer
  if (typeof g.DOMParser === 'undefined' && g.document && document.implementation) {
    var DPr = function DOMParser() {};
    DPr.prototype.parseFromString = function (str, type) {
      type = String(type || 'text/html').toLowerCase();
      var d = document.implementation.createHTMLDocument('');
      var s = String(str), html = d.documentElement;
      if (type === 'text/html') {
        var m = /<html[\s>]/i.test(s);
        if (m) { s = s.replace(/^[\s\S]*?<html[^>]*>/i, '').replace(/<\/html>[\s\S]*$/i, ''); }
        var hm = /<head[^>]*>([\s\S]*?)<\/head>/i.exec(s);
        var bm = /<body[^>]*>([\s\S]*?)(<\/body>|$)/i.exec(s);
        if (hm || bm) { d.head.innerHTML = hm ? hm[1] : ''; d.body.innerHTML = bm ? bm[1] : s.replace(/<head[^>]*>[\s\S]*?<\/head>/i, ''); }
        else d.body.innerHTML = s;
        var tm = d.querySelector('title'); if (tm) try { d.title = tm.textContent; } catch (e) {}
        return d;
      }
      // XML / SVG: HTML ayristirici ile yaklasik; kok oge documentElement olarak sunulur
      s = s.replace(/^\s*<\?xml[^>]*\?>/, '').replace(/<!DOCTYPE[^>]*>/i, '');
      var holder = d.createElement('div');
      holder.innerHTML = s;
      var root = holder.firstElementChild;
      while (html.firstChild) html.removeChild(html.firstChild);
)JS",
LR"JS(      if (root) {
        Object.defineProperty(d, 'documentElement', { value: root, configurable: true });
        d.appendChild ? (function () { try { d.removeChild(html); d.appendChild(root); } catch (e) { html.appendChild(root); } })() : html.appendChild(root);
      } else {
        var pe = d.createElement('parsererror'); pe.textContent = 'XML Parsing Error'; html.appendChild(pe);
        Object.defineProperty(d, 'documentElement', { value: pe, configurable: true });
      }
      Object.defineProperty(d, 'contentType', { value: type, configurable: true });
      return d;
    };
    ctor('DOMParser', DPr);
  }
  if (typeof g.XMLSerializer === 'undefined') {
    var XS = function XMLSerializer() {};
    XS.prototype.serializeToString = function (n) {
      if (!n) return '';
      if (n.nodeType === 9) return n.documentElement ? n.documentElement.outerHTML : '';
      if (n.nodeType === 11) { var s = ''; n.childNodes.forEach(function (c) { s += XS.prototype.serializeToString(c); }); return s; }
      if (n.nodeType === 3) return String(n.textContent).replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;');
      if (n.nodeType === 8) return '<!--' + n.textContent + '-->';
      var h = n.outerHTML || '';
      if (n.localName === 'svg' && !/^<svg[^>]*\sxmlns=/.test(h)) h = h.replace(/^<svg/, '<svg xmlns="http://www.w3.org/2000/svg"');
      return h;
    };
    ctor('XMLSerializer', XS);
  }
  if (g.document && document.implementation) {
    var impl = document.implementation;
    if (!impl.createDocumentType) impl.createDocumentType = function (q, p, s) { return { nodeType: 10, name: String(q), publicId: String(p || ''), systemId: String(s || ''), nodeName: String(q) }; };
    if (!impl.createDocument) impl.createDocument = function (ns, q) {
      var d = impl.createHTMLDocument('');
      var h = d.documentElement;
      while (h.firstChild) h.removeChild(h.firstChild);
      if (q) { var el = d.createElement(String(q)); try { d.removeChild(h); d.appendChild(el); } catch (e) { h.appendChild(el); } try { Object.defineProperty(d, 'documentElement', { value: el, configurable: true }); } catch (e) {} }
      return d;
    };
    var origImpl = Object.getOwnPropertyDescriptor(Object.getPrototypeOf(document), 'implementation');
    if (origImpl && origImpl.get) Object.defineProperty(document, 'implementation', { value: impl, configurable: true });
  }
}).call(this); } catch (e) { try { console.error('[merOS uyumluluk paketi] bolum hatasi: ' + (e && e.stack || e)); } catch (x) {} } })();
// ---------------- navigator, ag yer tutuculari, cesitli globaller ----------------
(function () { try { (function () {
  'use strict';
)JS",
LR"JS(  var NATIVE_ON = (function () { try { var t = new EventTarget(), n = 0; t.onmerx = function () { n++; }; t.dispatchEvent(new Event('merx')); return n > 0; } catch (e) { return false; } })();   // yerel dispatchEvent on<olay>'i kendisi cagiriyor mu
  var g = globalThis;
  function def(o, k, v) { if (o && !(k in o)) Object.defineProperty(o, k, { value: v, writable: true, configurable: true }); }
  function ctor(name, fn) { if (typeof g[name] === 'undefined') Object.defineProperty(g, name, { value: fn, writable: true, configurable: true }); return g[name]; }
  function et(proto) { var t = new EventTarget(); if (proto) Object.setPrototypeOf(t, proto); return t; }
  var nav = g.navigator;
  if (nav) {
    var cv = (/Chrome\/(\d+)/.exec(nav.userAgent || '') || [0, '130'])[1];
    def(nav, 'userAgentData', {
      brands: [{ brand: 'Chromium', version: cv }, { brand: 'Not?A_Brand', version: '99' }], mobile: false, platform: 'Windows',
      getHighEntropyValues: function (h) { return Promise.resolve({ brands: this.brands, mobile: false, platform: 'Windows', platformVersion: '15.0.0', architecture: 'x86', bitness: '64', model: '', uaFullVersion: cv + '.0.0.0', fullVersionList: this.brands }); },
      toJSON: function () { return { brands: this.brands, mobile: false, platform: 'Windows' }; }
    });
    if (!('connection' in nav)) { var c = et(); c.effectiveType = '4g'; c.downlink = 10; c.rtt = 50; c.saveData = false; c.type = 'wifi'; def(nav, 'connection', c); }
    def(nav, 'permissions', { query: function (d) { var s = et(); s.state = d && (d.name === 'notifications' || d.name === 'geolocation' || d.name === 'camera' || d.name === 'microphone') ? 'prompt' : 'granted'; s.name = d && d.name; s.onchange = null; return Promise.resolve(s); } });
    def(nav, 'mediaDevices', (function () { var m = et(); m.enumerateDevices = function () { return Promise.resolve([]); }; m.getUserMedia = function () { return Promise.reject(new DOMException('Permission denied', 'NotAllowedError')); }; m.getDisplayMedia = m.getUserMedia; m.getSupportedConstraints = function () { return {}; }; return m; })());
    def(nav, 'getGamepads', function () { return []; });
    def(nav, 'vibrate', function () { return false; });
    def(nav, 'share', function () { return Promise.reject(new DOMException('Share canceled', 'AbortError')); });
    def(nav, 'canShare', function () { return false; });
    def(nav, 'deviceMemory', 8);
    def(nav, 'pdfViewerEnabled', false);
    def(nav, 'webdriver', false);
    def(nav, 'doNotTrack', '1');
    def(nav, 'globalPrivacyControl', true);
)JS",
LR"JS(    def(nav, 'locks', { request: function (name, a, b) { var fn = typeof a === 'function' ? a : b; return Promise.resolve().then(function () { return fn({ name: name, mode: 'exclusive' }); }); }, query: function () { return Promise.resolve({ held: [], pending: [] }); } });
    def(nav, 'storage', { estimate: function () { return Promise.resolve({ quota: 1073741824, usage: 0 }); }, persist: function () { return Promise.resolve(false); }, persisted: function () { return Promise.resolve(false); } });
    def(nav, 'scheduling', { isInputPending: function () { return false; } });
  }
  // Ag baglantisi gerektiren API'ler: hata ile kapanan yer tutucular (betik ReferenceError ile cokmesin)
  function failingSocket(name, extra) {
    var C = function (url) {
      if (!new.target) throw new TypeError("Failed to construct '" + name + "': Please use the 'new' operator");
      var s = et(C.prototype);
      s.url = String(url); s.readyState = 0; s.bufferedAmount = 0; s.protocol = ''; s.extensions = ''; s.binaryType = 'blob'; s.withCredentials = false;
      ['onopen', 'onmessage', 'onerror', 'onclose'].forEach(function (k) { s[k] = null; });
      setTimeout(function () {
        if (s.readyState === 3) return;
        s.readyState = 3;
        var e = new Event('error'); s.dispatchEvent(e); if (!NATIVE_ON && typeof s.onerror === 'function') s.onerror(e);
        if (extra === 'ws') { var c = new Event('close'); c.code = 1006; c.reason = ''; c.wasClean = false; s.dispatchEvent(c); if (!NATIVE_ON && typeof s.onclose === 'function') s.onclose(c); }
      }, 0);
      return s;
    };
    C.prototype = Object.create(EventTarget.prototype, { constructor: { value: C, writable: true, configurable: true } });
    C.prototype.close = function () { this.readyState = 3; };
    C.prototype.send = function () { if (this.readyState !== 1) throw new DOMException("Failed to execute 'send': Still in CONNECTING state.", 'InvalidStateError'); };
    C.CONNECTING = 0; C.OPEN = 1; C.CLOSING = 2; C.CLOSED = 3;
    if (extra !== 'ws') { C.CONNECTING = 0; C.OPEN = 1; C.CLOSED = 2; }
    Object.defineProperty(C, 'name', { value: name });
    return C;
  }
  // WebSocket: yerel kopru varsa gercek baglanti (WinHTTP), yoksa hata ile kapanan yer tutucu
  (function () {
    var wsOpen = g['\u0002wsOpen'], wsSend = g['\u0002wsSend'], wsClose = g['\u0002wsClose'], wsAbort = g['\u0002wsAbort'];
    if (typeof wsOpen !== 'function') { ctor('WebSocket', failingSocket('WebSocket', 'ws')); return; }
    var ST = new WeakMap();
    function dex(msg, name) { return typeof DOMException === 'function' ? new DOMException(msg, name) : new Error(name + ': ' + msg); }
)JS",
LR"JS(    function u8len(s) { var n = 0; for (var i = 0; i < s.length; i++) { var c = s.charCodeAt(i); n += c < 0x80 ? 1 : c < 0x800 ? 2 : (c >= 0xD800 && c < 0xDC00) ? (i++, 4) : 3; } return n; }
    function sizeOf(d) { return typeof d === 'string' ? u8len(d) : d && (d.byteLength != null ? d.byteLength : d.size != null ? d.size : 0) || 0; }
    function fireW(w, e) { w.dispatchEvent(e); if (!NATIVE_ON && typeof w['on' + e.type] === 'function') { try { w['on' + e.type](e); } catch (x) { console.error(x); } } }
    var TOKEN = /^[!#$%&'*+\-.^_`|~0-9A-Za-z]+$/;
    var WS = function WebSocket(url, protocols) {
      if (!new.target) throw new TypeError("Failed to construct 'WebSocket': Please use the 'new' operator, this DOM object constructor cannot be called as a function.");
      if (arguments.length < 1) throw new TypeError("Failed to construct 'WebSocket': 1 argument required, but only 0 present.");
      var raw = String(url), u;
      // URL ayristiricisi ws/wss'yi ozel sema olarak tanimiyor: http(s) uzerinden ayristir
      try { u = new URL(raw.replace(/^\s*ws(s?):/i, 'http$1:'), (g.document && document.baseURI) || (g.location && g.location.href)); }
      catch (e) { throw dex("Failed to construct 'WebSocket': The URL '" + raw + "' is invalid.", 'SyntaxError'); }
      var href = u.href.replace(/^http(s?):/i, 'ws$1:');
      var scheme = href.slice(0, href.indexOf(':') + 1).toLowerCase();
      if (scheme !== 'ws:' && scheme !== 'wss:') throw dex("Failed to construct 'WebSocket': The URL's scheme must be either 'http', 'https', 'ws', or 'wss'. '" + u.protocol + "' is not allowed.", 'SyntaxError');
      if (u.hash) href = href.slice(0, href.indexOf('#'));
      if (u.hash) throw dex("Failed to construct 'WebSocket': The URL contains a fragment identifier ('" + u.hash + "'). Fragment identifiers are not allowed in WebSocket URLs.", 'SyntaxError');
      if (scheme === 'ws:' && g.location && g.location.protocol === 'https:' && !/^(localhost|127\.0\.0\.1|\[::1\])$/.test(u.hostname))
        throw dex("Failed to construct 'WebSocket': An insecure WebSocket connection may not be initiated from a page loaded over HTTPS.", 'SecurityError');
      var list = protocols === undefined ? [] : (typeof protocols === 'object' && protocols !== null && typeof protocols[Symbol.iterator] === 'function') ? Array.from(protocols, String) : [String(protocols)];
      for (var i = 0; i < list.length; i++) {
        if (!TOKEN.test(list[i]) || list.indexOf(list[i]) !== i)
          throw dex("Failed to construct 'WebSocket': The subprotocol '" + list[i] + "' is invalid.", 'SyntaxError');
      }
      var w = new EventTarget(); Object.setPrototypeOf(w, new.target.prototype);
      ['onopen', 'onmessage', 'onerror', 'onclose'].forEach(function (k) { w[k] = null; });
)JS",
LR"JS(      var st = { url: href, readyState: 0, bufferedAmount: 0, protocol: '', extensions: '', binaryType: 'blob', id: 0, origin: u.origin || '' };
      ST.set(w, st);
      st.id = wsOpen(w, href, list.join(', '));
      if (!st.id) setTimeout(function () { w['\u0002ev']('error'); w['\u0002ev']('close', 1006, '', false); }, 0);
      return w;
    };
    var P = WS.prototype = Object.create(EventTarget.prototype, { constructor: { value: WS, writable: true, configurable: true } });
    ['url', 'readyState', 'bufferedAmount', 'protocol', 'extensions'].forEach(function (k) {
      Object.defineProperty(P, k, { get: function () { var s = ST.get(this); return s ? s[k] : undefined; }, configurable: true, enumerable: true });
    });
    Object.defineProperty(P, 'binaryType', {
      get: function () { var s = ST.get(this); return s ? s.binaryType : undefined; },
      set: function (v) { var s = ST.get(this); if (s && (v === 'blob' || v === 'arraybuffer')) s.binaryType = v; },
      configurable: true, enumerable: true
    });
    P.send = function (data) {
      var s = ST.get(this);
      if (!s) throw new TypeError('Illegal invocation');
      if (s.readyState === 0) throw dex("Failed to execute 'send' on 'WebSocket': Still in CONNECTING state.", 'InvalidStateError');
      if (s.readyState !== 1) { s.bufferedAmount += sizeOf(data); return; }
      if (typeof data !== 'string' && !(data instanceof ArrayBuffer) && !ArrayBuffer.isView(data) && !(g.Blob && data instanceof Blob)) data = String(data);
      wsSend(s.id, data);
    };
    P.close = function (code, reason) {
      var s = ST.get(this);
      if (!s) throw new TypeError('Illegal invocation');
      if (code !== undefined) {
        code = Number(code) | 0;
        if (code !== 1000 && (code < 3000 || code > 4999)) throw dex("Failed to execute 'close' on 'WebSocket': The close code must be either 1000, or between 3000 and 4999. " + code + ' is neither.', 'InvalidAccessError');
      }
      reason = reason === undefined ? '' : String(reason);
      if (u8len(reason) > 123) throw dex("Failed to execute 'close' on 'WebSocket': The close reason must not be greater than 123 UTF-8 bytes.", 'SyntaxError');
      if (s.readyState >= 2) return;
      var self = this, wasOpen = s.readyState === 1;
      s.readyState = 2;
      wsClose(s.id, code === undefined ? 1000 : code, reason);
      // karsi taraf kapatma cercevesini yanitlamazsa 5 sn sonra baglantiyi kes
      if (wasOpen) setTimeout(function () { if (s.readyState !== 3) { wsAbort(s.id); self['\u0002ev']('close', 1006, '', false); } }, 5000);
    };
    Object.defineProperty(P, '\u0002ev', {
      value: function (type, a, b, c) {
        var s = ST.get(this);
        if (!s || s.readyState === 3) return;
        try {
)JS",
LR"JS(          if (type === 'open') {
            if (s.readyState !== 0) return;
            s.readyState = 1; s.protocol = a || '';
            fireW(this, new Event('open'));
          } else if (type === 'message') {
            if (s.readyState !== 1) return;
            var data = typeof a === 'string' ? a : (s.binaryType === 'arraybuffer' ? a : new Blob([a]));
            var e;
            try { e = new MessageEvent('message', { data: data, origin: s.origin }); } catch (x) { e = new Event('message'); }
            if (e.data !== data) { try { Object.defineProperty(e, 'data', { value: data }); } catch (x) {} }
            if (e.origin !== s.origin) { try { Object.defineProperty(e, 'origin', { value: s.origin }); } catch (x) {} }
            fireW(this, e);
          } else if (type === 'error') {
            fireW(this, new Event('error'));
          } else if (type === 'close') {
            s.readyState = 3;
            var ce;
            try { ce = new CloseEvent('close', { code: a, reason: b || '', wasClean: !!c }); } catch (x) { ce = new Event('close'); ce.code = a; ce.reason = b || ''; ce.wasClean = !!c; }
            fireW(this, ce);
          }
        } catch (x) { console.error(x); }
      },
      configurable: true
    });
    WS.CONNECTING = P.CONNECTING = 0; WS.OPEN = P.OPEN = 1; WS.CLOSING = P.CLOSING = 2; WS.CLOSED = P.CLOSED = 3;
    Object.defineProperty(P, Symbol.toStringTag, { value: 'WebSocket', configurable: true });
    ctor('WebSocket', WS);
  })();
  ctor('EventSource', failingSocket('EventSource', 'es'));
  // Gorsel alan (visualViewport)
  if (typeof g.visualViewport === 'undefined') {
    var vv = et();
    Object.defineProperties(vv, {
      width: { get: function () { return g.innerWidth; } }, height: { get: function () { return g.innerHeight; } },
      offsetLeft: { value: 0 }, offsetTop: { value: 0 }, pageLeft: { get: function () { return g.scrollX || 0; } }, pageTop: { get: function () { return g.scrollY || 0; } }, scale: { value: 1 }
    });
    vv.onresize = null; vv.onscroll = null;
    ctor('visualViewport', vv);
  }
  // Ilkel kurucular (instanceof kontrolleri icin)
  if (g.document) {
    try { if (typeof g.CSSStyleDeclaration === 'undefined') { var sp = Object.getPrototypeOf(document.createElement('div').style); var CSD = function CSSStyleDeclaration() { throw new TypeError('Illegal constructor'); }; CSD.prototype = sp; ctor('CSSStyleDeclaration', CSD); } } catch (e) {}
    try { if (typeof g.TreeWalker === 'undefined' && document.createTreeWalker) { var tw = document.createTreeWalker(document); var TW = function TreeWalker() { throw new TypeError('Illegal constructor'); }; TW.prototype = Object.getPrototypeOf(tw); ctor('TreeWalker', TW); } } catch (e) {}
)JS",
LR"JS(    try { if (typeof g.NodeIterator === 'undefined' && document.createNodeIterator) { var ni = document.createNodeIterator(document); var NI = function NodeIterator() { throw new TypeError('Illegal constructor'); }; NI.prototype = Object.getPrototypeOf(ni); ctor('NodeIterator', NI); } } catch (e) {}
    if (typeof document.startViewTransition !== 'function') {
      def(document, 'startViewTransition', function (cb) {
        var p = Promise.resolve().then(function () { return typeof cb === 'function' ? cb() : (cb && cb.update ? cb.update() : undefined); });
        return { updateCallbackDone: p, ready: p, finished: p, skipTransition: function () {}, types: new Set() };
      });
    }
  }
  if (typeof g.Notification === 'undefined') {
    var N = function Notification() { throw new TypeError('Notifications are disabled in merOS Shield'); };
    N.permission = 'denied';
    N.requestPermission = function (cb) { if (typeof cb === 'function') cb('denied'); return Promise.resolve('denied'); };
    ctor('Notification', N);
  }
  def(g, 'trustedTypes', { createPolicy: function (n, r) { return { name: n, createHTML: function (s) { return r && r.createHTML ? r.createHTML(s) : s; }, createScript: function (s) { return r && r.createScript ? r.createScript(s) : s; }, createScriptURL: function (s) { return r && r.createScriptURL ? r.createScriptURL(s) : s; } }; },
    isHTML: function () { return false; }, isScript: function () { return false; }, isScriptURL: function () { return false; }, emptyHTML: '', emptyScript: '', defaultPolicy: null, getAttributeType: function () { return null; } });
  if (typeof g.SharedArrayBuffer === 'undefined') { /* yalitilmis koken olmadan tarayicilarda da yoktur */ }
}).call(this); } catch (e) { try { console.error('[merOS uyumluluk paketi] bolum hatasi: ' + (e && e.stack || e)); } catch (x) {} } })();
// ---------------- IndexedDB (bellek ici; sekme omru boyunca) ----------------
(function () { try { (function () {
  'use strict';
  var NATIVE_ON = (function () { try { var t = new EventTarget(), n = 0; t.onmerx = function () { n++; }; t.dispatchEvent(new Event('merx')); return n > 0; } catch (e) { return false; } })();   // yerel dispatchEvent on<olay>'i kendisi cagiriyor mu
  var g = globalThis;
  if (typeof g.indexedDB !== 'undefined') return;
  function ctor(name, fn) { if (typeof g[name] === 'undefined') Object.defineProperty(g, name, { value: fn, writable: true, configurable: true }); return g[name]; }
  function later(fn) { setTimeout(fn, 0); }
  function domErr(name, msg) { return typeof DOMException === 'function' ? new DOMException(msg || name, name) : Object.assign(new Error(msg || name), { name: name }); }
)JS",
LR"JS(  function clone(v) { try { return typeof structuredClone === 'function' ? structuredClone(v) : JSON.parse(JSON.stringify(v)); } catch (e) { throw domErr('DataCloneError', String(e && e.message || e)); } }
  // anahtar karsilastirma (sayi < tarih < dize < ikili < dizi)
  function ktype(k) { return typeof k === 'number' ? 1 : k instanceof Date ? 2 : typeof k === 'string' ? 3 : (k instanceof ArrayBuffer || ArrayBuffer.isView(k)) ? 4 : Array.isArray(k) ? 5 : 0; }
  function validKey(k) { var t = ktype(k); if (!t || (t === 1 && isNaN(k)) || (t === 2 && isNaN(k.getTime()))) return false; if (t === 5) return k.every(validKey); return true; }
  function cmp(a, b) {
    var ta = ktype(a), tb = ktype(b);
    if (ta !== tb) return ta < tb ? -1 : 1;
    if (ta === 2) { a = a.getTime(); b = b.getTime(); }
    if (ta === 5) { for (var i = 0; i < Math.min(a.length, b.length); i++) { var c = cmp(a[i], b[i]); if (c) return c; } return a.length === b.length ? 0 : a.length < b.length ? -1 : 1; }
    if (ta === 4) { var ua = new Uint8Array(a.buffer || a), ub = new Uint8Array(b.buffer || b); for (var j = 0; j < Math.min(ua.length, ub.length); j++) if (ua[j] !== ub[j]) return ua[j] < ub[j] ? -1 : 1; return ua.length === ub.length ? 0 : ua.length < ub.length ? -1 : 1; }
    return a < b ? -1 : a > b ? 1 : 0;
  }
  function getPath(v, p) {
    if (Array.isArray(p)) return p.map(function (x) { return getPath(v, x); });
    if (p === '') return v;
    var parts = String(p).split('.'), o = v;
    for (var i = 0; i < parts.length; i++) { if (o == null) return undefined; o = o[parts[i]]; }
    return o;
  }
  function setPath(v, p, k) { var parts = String(p).split('.'), o = v; for (var i = 0; i < parts.length - 1; i++) { if (o[parts[i]] == null) o[parts[i]] = {}; o = o[parts[i]]; } o[parts[parts.length - 1]] = k; }
  // IDBKeyRange
  function KR(lower, upper, lo, uo) { this.lower = lower; this.upper = upper; this.lowerOpen = !!lo; this.upperOpen = !!uo; }
  KR.prototype.includes = function (k) {
    if (this.lower !== undefined) { var c = cmp(k, this.lower); if (c < 0 || (c === 0 && this.lowerOpen)) return false; }
    if (this.upper !== undefined) { var d = cmp(k, this.upper); if (d > 0 || (d === 0 && this.upperOpen)) return false; }
    return true;
  };
  KR.only = function (k) { return new KR(k, k, false, false); };
  KR.lowerBound = function (k, o) { return new KR(k, undefined, o, false); };
  KR.upperBound = function (k, o) { return new KR(undefined, k, false, o); };
  KR.bound = function (a, b, lo, uo) { if (cmp(a, b) > 0) throw domErr('DataError'); return new KR(a, b, lo, uo); };
  ctor('IDBKeyRange', KR);
  function toRange(q) { return q == null ? null : q instanceof KR ? q : KR.only(q); }
  // olay hedefi tabanli istek
)JS",
LR"JS(  function Req(source, tx) { var r = new EventTarget(); Object.setPrototypeOf(r, Req.prototype); r.readyState = 'pending'; r.result = undefined; r.error = null; r.source = source || null; r.transaction = tx || null; r.onsuccess = r.onerror = null; return r; }
  Req.prototype = Object.create(EventTarget.prototype, { constructor: { value: Req, writable: true, configurable: true } });
  ctor('IDBRequest', Req);
  function fire(t, type, extra) {
    var e = new Event(type, { bubbles: type === 'error', cancelable: type === 'error' });
    if (extra) for (var k in extra) e[k] = extra[k];
    t.dispatchEvent(e);
    var h = t['on' + type];
    if (!NATIVE_ON && typeof h === 'function') h.call(t, e);
    return e;
  }
  function succeed(r, v) { r.readyState = 'done'; r.result = v; fire(r, 'success'); }
  function fail(r, err) { r.readyState = 'done'; r.error = err; var e = fire(r, 'error'); if (r.transaction && !e.defaultPrevented) r.transaction.abort(err); }
  var DBS = Object.create(null);   // ad -> { version, stores: { ad -> {keyPath, autoIncrement, next, recs:[[k,v]], indexes:{}} } }
  // nesne deposu verisi uzerinde islemler
  function sortedIndex(recs, k) { var lo = 0, hi = recs.length; while (lo < hi) { var m = (lo + hi) >> 1; if (cmp(recs[m][0], k) < 0) lo = m + 1; else hi = m; } return lo; }
  function Store(tx, name, meta) { this.transaction = tx; this.name = name; this._m = meta; this.keyPath = meta.keyPath === undefined ? null : meta.keyPath; this.autoIncrement = !!meta.autoIncrement; }
  Object.defineProperty(Store.prototype, 'indexNames', { get: function () { return domList(Object.keys(this._m.indexes)); } });
  function domList(a) { a = a.slice().sort(); a.contains = function (n) { return a.indexOf(n) >= 0; }; a.item = function (i) { return a[i] === undefined ? null : a[i]; }; return a; }
  Store.prototype._req = function (fn) {
    var tx = this.transaction, r = Req(this, tx);
    if (tx._done) throw domErr('TransactionInactiveError', 'The transaction has finished.');
    tx._pending++;
    later(function () {
      tx._pending--;
      if (tx._aborted) { r.readyState = 'done'; r.error = domErr('AbortError'); return tx._check(); }
      try { succeed(r, fn()); } catch (e) { fail(r, e); }
      tx._check();
    });
    return r;
  };
  Store.prototype._write = function (v, key, noOverwrite) {
    if (this.transaction.mode === 'readonly') throw domErr('ReadOnlyError', 'The transaction is read-only.');
    var m = this._m, self = this;
    v = clone(v);
    return this._req(function () {
      var k = key;
      if (m.keyPath != null) {
        if (key !== undefined) throw domErr('DataError', 'An object store that uses in-line keys cannot have a key argument.');
        k = getPath(v, m.keyPath);
)JS",
LR"JS(        if (k === undefined && m.autoIncrement) { k = m.next++; setPath(v, m.keyPath, k); }
      } else if (k === undefined && m.autoIncrement) k = m.next++;
      if (!validKey(k)) throw domErr('DataError', 'Data provided to an operation does not meet requirements.');
      if (typeof k === 'number' && m.autoIncrement && k >= m.next) m.next = Math.floor(k) + 1;
      var i = sortedIndex(m.recs, k);
      var exists = i < m.recs.length && cmp(m.recs[i][0], k) === 0;
      if (exists && noOverwrite) throw domErr('ConstraintError', 'Key already exists in the object store.');
      for (var iname in m.indexes) {
        var ix = m.indexes[iname];
        if (!ix.unique) continue;
        var ik = getPath(v, ix.keyPath);
        if (ik !== undefined && m.recs.some(function (r) { return cmp(r[0], k) !== 0 && validKey(getPath(r[1], ix.keyPath)) && cmp(getPath(r[1], ix.keyPath), ik) === 0; })) throw domErr('ConstraintError', 'Unable to add key to index: at least one key does not satisfy the uniqueness requirements.');
      }
      if (exists) m.recs[i][1] = v; else m.recs.splice(i, 0, [k, v]);
      return k;
    });
  };
  Store.prototype.put = function (v, k) { return this._write(v, k, false); };
  Store.prototype.add = function (v, k) { return this._write(v, k, true); };
  Store.prototype._match = function (q) { var rg = toRange(q); return this._m.recs.filter(function (r) { return !rg || rg.includes(r[0]); }); };
  Store.prototype.get = function (q) { var self = this; return this._req(function () { var r = self._match(q)[0]; return r ? clone(r[1]) : undefined; }); };
  Store.prototype.getKey = function (q) { var self = this; return this._req(function () { var r = self._match(q)[0]; return r ? r[0] : undefined; }); };
  Store.prototype.getAll = function (q, n) { var self = this; return this._req(function () { return self._match(q).slice(0, n || undefined).map(function (r) { return clone(r[1]); }); }); };
  Store.prototype.getAllKeys = function (q, n) { var self = this; return this._req(function () { return self._match(q).slice(0, n || undefined).map(function (r) { return r[0]; }); }); };
  Store.prototype.count = function (q) { var self = this; return this._req(function () { return self._match(q).length; }); };
  Store.prototype['delete'] = function (q) {
    if (this.transaction.mode === 'readonly') throw domErr('ReadOnlyError', 'The transaction is read-only.');
    var m = this._m, rg = toRange(q);
    return this._req(function () { m.recs = m.recs.filter(function (r) { return !rg.includes(r[0]); }); return undefined; });
  };
  Store.prototype.clear = function () {
    if (this.transaction.mode === 'readonly') throw domErr('ReadOnlyError', 'The transaction is read-only.');
)JS",
LR"JS(    var m = this._m; return this._req(function () { m.recs = []; return undefined; });
  };
  function openCursor(src, list, dir, keysOnly, primary) {
    var r = Req(src, src.transaction || src.objectStore.transaction), tx = r.transaction;
    if (dir === 'prev' || dir === 'prevunique') list = list.slice().reverse();
    var pos = -1;
    var cur = { source: src, direction: dir || 'next', key: undefined, primaryKey: undefined, value: undefined, request: r };
    function step() {
      tx._pending++;
      later(function () {
        tx._pending--;
        pos++;
        if (pos >= list.length) { succeed(r, null); return tx._check(); }
        cur.key = list[pos][0]; cur.primaryKey = list[pos][2] !== undefined ? list[pos][2] : list[pos][0];
        if (!keysOnly) cur.value = clone(list[pos][1]);
        succeed(r, cur);
        tx._check();
      });
    }
    cur['continue'] = function (k) { if (k !== undefined) { while (pos + 1 < list.length && cmp(list[pos + 1][0], k) < 0) pos++; } r.readyState = 'pending'; step(); };
    cur.advance = function (n) { pos += (n | 0) - 1; r.readyState = 'pending'; step(); };
    cur.update = function (v) { return (primary || src).put(src.keyPath != null || (primary && primary.keyPath != null) ? v : v, (primary || src).keyPath != null ? undefined : cur.primaryKey); };
    cur['delete'] = function () { return (primary || src)['delete'](cur.primaryKey); };
    step();
    return r;
  }
  Store.prototype.openCursor = function (q, dir) { return openCursor(this, this._match(q), dir, false); };
  Store.prototype.openKeyCursor = function (q, dir) { return openCursor(this, this._match(q), dir, true); };
  Store.prototype.createIndex = function (name, keyPath, opt) {
    var db = this.transaction.db;
    if (!db._upgrading) throw domErr('InvalidStateError', 'Indexes can only be created during a version change.');
    this._m.indexes[name] = { keyPath: keyPath, unique: !!(opt && opt.unique), multiEntry: !!(opt && opt.multiEntry) };
    return this.index(name);
  };
  Store.prototype.deleteIndex = function (name) { delete this._m.indexes[name]; };
  Store.prototype.index = function (name) {
    var ix = this._m.indexes[name];
    if (!ix) throw domErr('NotFoundError', "Index '" + name + "' not found");
    return new Index(this, name, ix);
  };
  ctor('IDBObjectStore', Store);
  function Index(store, name, ix) { this.objectStore = store; this.name = name; this.keyPath = ix.keyPath; this.unique = ix.unique; this.multiEntry = ix.multiEntry; this._ix = ix; }
  Index.prototype._entries = function (q) {
    var rg = toRange(q), ix = this._ix, out = [];
    this.objectStore._m.recs.forEach(function (r) {
      var k = getPath(r[1], ix.keyPath);
      var ks = ix.multiEntry && Array.isArray(k) ? k : [k];
)JS",
LR"JS(      ks.forEach(function (kk) { if (validKey(kk) && (!rg || rg.includes(kk))) out.push([kk, r[1], r[0]]); });
    });
    out.sort(function (a, b) { return cmp(a[0], b[0]) || cmp(a[2], b[2]); });
    return out;
  };
  Index.prototype._req = function (fn) { return Store.prototype._req.call(this.objectStore, fn); };
  Index.prototype.get = function (q) { var s = this; return this._req(function () { var e = s._entries(q)[0]; return e ? clone(e[1]) : undefined; }); };
  Index.prototype.getKey = function (q) { var s = this; return this._req(function () { var e = s._entries(q)[0]; return e ? e[2] : undefined; }); };
  Index.prototype.getAll = function (q, n) { var s = this; return this._req(function () { return s._entries(q).slice(0, n || undefined).map(function (e) { return clone(e[1]); }); }); };
  Index.prototype.getAllKeys = function (q, n) { var s = this; return this._req(function () { return s._entries(q).slice(0, n || undefined).map(function (e) { return e[2]; }); }); };
  Index.prototype.count = function (q) { var s = this; return this._req(function () { return s._entries(q).length; }); };
  Index.prototype.openCursor = function (q, dir) { this.transaction = this.objectStore.transaction; return openCursor(this, this._entries(q), dir, false, this.objectStore); };
  Index.prototype.openKeyCursor = function (q, dir) { this.transaction = this.objectStore.transaction; return openCursor(this, this._entries(q), dir, true, this.objectStore); };
  ctor('IDBIndex', Index);
  // islem (transaction)
  function Tx(db, names, mode) {
    var t = new EventTarget(); Object.setPrototypeOf(t, Tx.prototype);
    t.db = db; t.mode = mode || 'readonly'; t.error = null; t.durability = 'default';
    t.objectStoreNames = domList(names); t._pending = 0; t._done = false; t._aborted = false; t._stores = {};
    t.oncomplete = t.onerror = t.onabort = null;
    t._snap = null;
    if (t.mode !== 'readonly') { t._snap = JSON.stringify(Object.keys(db._d.stores)); t._backup = {}; names.forEach(function (n) { var m = db._d.stores[n]; if (m) t._backup[n] = { recs: m.recs.map(function (r) { return [r[0], r[1]]; }), next: m.next }; }); }
    later(function () { t._check(); });
    return t;
  }
  Tx.prototype = Object.create(EventTarget.prototype, { constructor: { value: Tx, writable: true, configurable: true } });
  Tx.prototype.objectStore = function (n) {
    if (this.objectStoreNames.indexOf(n) < 0 || !this.db._d.stores[n]) throw domErr('NotFoundError', "One of the specified object stores was not found.");
    return this._stores[n] || (this._stores[n] = new Store(this, n, this.db._d.stores[n]));
  };
  Tx.prototype._check = function () {
    var t = this;
    if (t._done || t._pending > 0) return;
    later(function () {
      if (t._done || t._pending > 0) return;
)JS",
LR"JS(      t._done = true;
      if (t._aborted) return;
      fire(t, 'complete');
      if (t._onfinish) t._onfinish();
    });
  };
  Tx.prototype.abort = function (err) {
    if (this._done && !this._aborted) return;
    var t = this;
    t._aborted = true; t._done = true; t.error = err || null;
    if (t._backup) for (var n in t._backup) { var m = t.db._d.stores[n]; if (m) { m.recs = t._backup[n].recs; m.next = t._backup[n].next; } }
    later(function () { fire(t, 'abort'); if (t._onfinish) t._onfinish(); });
  };
  Tx.prototype.commit = function () { this._check(); };
  ctor('IDBTransaction', Tx);
  // veritabani
  function DB(name, d) {
    var db = new EventTarget(); Object.setPrototypeOf(db, DB.prototype);
    db.name = name; db._d = d; db._closed = false; db._upgrading = false;
    db.onversionchange = db.onclose = db.onabort = db.onerror = null;
    return db;
  }
  DB.prototype = Object.create(EventTarget.prototype, { constructor: { value: DB, writable: true, configurable: true } });
  Object.defineProperty(DB.prototype, 'version', { get: function () { return this._d.version; } });
  Object.defineProperty(DB.prototype, 'objectStoreNames', { get: function () { return domList(Object.keys(this._d.stores)); } });
  DB.prototype.createObjectStore = function (name, opt) {
    if (!this._upgrading) throw domErr('InvalidStateError', 'Object stores can only be created during a version change.');
    if (this._d.stores[name]) throw domErr('ConstraintError', 'An object store with the specified name already exists.');
    this._d.stores[name] = { keyPath: opt && opt.keyPath != null ? opt.keyPath : undefined, autoIncrement: !!(opt && opt.autoIncrement), next: 1, recs: [], indexes: {} };
    var tx = this._vtx;
    if (tx && tx.objectStoreNames.indexOf(name) < 0) tx.objectStoreNames.push(name);
    return tx ? tx.objectStore(name) : new Store(null, name, this._d.stores[name]);
  };
  DB.prototype.deleteObjectStore = function (name) { if (!this._upgrading) throw domErr('InvalidStateError'); delete this._d.stores[name]; };
  DB.prototype.transaction = function (names, mode) {
    if (this._closed) throw domErr('InvalidStateError', 'The database connection is closing.');
    names = typeof names === 'string' ? [names] : Array.prototype.slice.call(names);
    for (var i = 0; i < names.length; i++) if (!this._d.stores[names[i]]) throw domErr('NotFoundError', 'One of the specified object stores was not found.');
    return Tx(this, names, mode);
  };
  DB.prototype.close = function () { this._closed = true; };
  ctor('IDBDatabase', DB);
  function OpenReq() { var r = Req(null, null); Object.setPrototypeOf(r, OpenReq.prototype); r.onupgradeneeded = r.onblocked = null; return r; }
)JS",
LR"JS(  OpenReq.prototype = Object.create(Req.prototype, { constructor: { value: OpenReq, writable: true, configurable: true } });
  ctor('IDBOpenDBRequest', OpenReq);
  var factory = {
    open: function (name, version) {
      name = String(name);
      if (version !== undefined && (!(version >= 1) || version !== Math.floor(version))) throw new TypeError("Failed to execute 'open' on 'IDBFactory': The version provided must not be 0.");
      var r = OpenReq();
      later(function () {
        var d = DBS[name], isNew = !d;
        if (!d) d = DBS[name] = { version: 0, stores: Object.create(null) };
        var want = version === undefined ? (d.version || 1) : version;
        if (want < d.version) { if (isNew) delete DBS[name]; return fail(r, domErr('VersionError', 'The requested version (' + want + ') is less than the existing version (' + d.version + ').')); }
        var db = DB(name, d);
        if (want > d.version) {
          var old = d.version;
          d.version = want;
          db._upgrading = true;
          var tx = Tx(db, Object.keys(d.stores), 'versionchange');
          db._vtx = tx;
          r.transaction = tx; r.result = db; r.readyState = 'done';
          tx._pending++;
          try { fire(r, 'upgradeneeded', { oldVersion: old, newVersion: want }); } catch (e) { setTimeout(function () { throw e; }); }
          tx._pending--;
          tx._onfinish = function () {
            db._upgrading = false; db._vtx = null; r.transaction = null;
            if (tx._aborted) { d.version = old; if (isNew) delete DBS[name]; return fail(r, domErr('AbortError', 'Version change transaction was aborted.')); }
            succeed(r, db);
          };
          tx._check();
        } else succeed(r, db);
      });
      return r;
    },
    deleteDatabase: function (name) { var r = OpenReq(); later(function () { var old = DBS[name] ? DBS[name].version : 0; delete DBS[name]; r.readyState = 'done'; r.result = undefined; fire(r, 'success', { oldVersion: old, newVersion: null }); }); return r; },
    databases: function () { return Promise.resolve(Object.keys(DBS).map(function (n) { return { name: n, version: DBS[n].version }; })); },
    cmp: function (a, b) { if (!validKey(a) || !validKey(b)) throw domErr('DataError'); return cmp(a, b); }
  };
  ctor('IDBFactory', function IDBFactory() { throw new TypeError('Illegal constructor'); });
  Object.setPrototypeOf(factory, IDBFactory.prototype);
  ctor('indexedDB', factory);
}).call(this); } catch (e) { try { console.error('[merOS uyumluluk paketi] bolum hatasi: ' + (e && e.stack || e)); } catch (x) {} } })();
// ---------------- crypto.subtle.digest (SHA-1 / SHA-256 / SHA-384 / SHA-512) ----------------
(function () { try { (function () {
  'use strict';
  var g = globalThis;
)JS",
LR"JS(  if (!g.crypto || g.crypto.subtle) return;
  function bytes(d) {
    if (d instanceof ArrayBuffer) return new Uint8Array(d);
    if (ArrayBuffer.isView(d)) return new Uint8Array(d.buffer, d.byteOffset, d.byteLength);
    throw new TypeError("Failed to execute 'digest' on 'SubtleCrypto': parameter 2 is not of type 'ArrayBuffer or ArrayBufferView'.");
  }
  function pad(m, lenBytes, big) {
    var bl = m.length * 8, n = m.length + 1 + lenBytes;
    var total = Math.ceil(n / (lenBytes * 4)) * (lenBytes * 4);
    var p = new Uint8Array(total); p.set(m); p[m.length] = 0x80;
    var hi = Math.floor(bl / 4294967296), lo = bl >>> 0, e = total;
    p[e - 1] = lo & 255; p[e - 2] = (lo >>> 8) & 255; p[e - 3] = (lo >>> 16) & 255; p[e - 4] = lo >>> 24;
    p[e - 5] = hi & 255; p[e - 6] = (hi >>> 8) & 255; p[e - 7] = (hi >>> 16) & 255; p[e - 8] = hi >>> 24;
    return p;
  }
  function words(p) { var w = new Uint32Array(p.length / 4); for (var i = 0; i < w.length; i++) w[i] = (p[4 * i] << 24 | p[4 * i + 1] << 16 | p[4 * i + 2] << 8 | p[4 * i + 3]) >>> 0; return w; }
  function out32(h) { var o = new Uint8Array(h.length * 4); for (var i = 0; i < h.length; i++) { o[4 * i] = h[i] >>> 24; o[4 * i + 1] = (h[i] >>> 16) & 255; o[4 * i + 2] = (h[i] >>> 8) & 255; o[4 * i + 3] = h[i] & 255; } return o.buffer; }
  function rotl(x, n) { return (x << n | x >>> (32 - n)) >>> 0; }
  function rotr(x, n) { return (x >>> n | x << (32 - n)) >>> 0; }
  function sha1(m) {
    var w = words(pad(m, 8)), h = [0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0], W = new Uint32Array(80);
    for (var b = 0; b < w.length; b += 16) {
      for (var t = 0; t < 80; t++) W[t] = t < 16 ? w[b + t] : rotl(W[t - 3] ^ W[t - 8] ^ W[t - 14] ^ W[t - 16], 1);
      var A = h[0], B = h[1], C = h[2], D = h[3], E = h[4];
      for (t = 0; t < 80; t++) {
        var f = t < 20 ? (B & C) | (~B & D) : t < 40 ? B ^ C ^ D : t < 60 ? (B & C) | (B & D) | (C & D) : B ^ C ^ D;
        var k = t < 20 ? 0x5A827999 : t < 40 ? 0x6ED9EBA1 : t < 60 ? 0x8F1BBCDC : 0xCA62C1D6;
        var T = (rotl(A, 5) + f + E + k + W[t]) >>> 0; E = D; D = C; C = rotl(B, 30); B = A; A = T;
      }
      h[0] = (h[0] + A) >>> 0; h[1] = (h[1] + B) >>> 0; h[2] = (h[2] + C) >>> 0; h[3] = (h[3] + D) >>> 0; h[4] = (h[4] + E) >>> 0;
    }
    return out32(h);
  }
)JS",
LR"JS(  var K256 = [0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2];
  function sha256(m) {
    var w = words(pad(m, 8)), h = [0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19], W = new Uint32Array(64);
    for (var b = 0; b < w.length; b += 16) {
      for (var t = 0; t < 64; t++) {
        if (t < 16) W[t] = w[b + t];
        else { var s0 = rotr(W[t - 15], 7) ^ rotr(W[t - 15], 18) ^ (W[t - 15] >>> 3), s1 = rotr(W[t - 2], 17) ^ rotr(W[t - 2], 19) ^ (W[t - 2] >>> 10); W[t] = (W[t - 16] + s0 + W[t - 7] + s1) >>> 0; }
      }
      var a = h[0], bb = h[1], c = h[2], d = h[3], e = h[4], f = h[5], gg = h[6], hh = h[7];
      for (t = 0; t < 64; t++) {
        var S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25), ch = (e & f) ^ (~e & gg), T1 = (hh + S1 + ch + K256[t] + W[t]) >>> 0;
        var S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22), mj = (a & bb) ^ (a & c) ^ (bb & c), T2 = (S0 + mj) >>> 0;
        hh = gg; gg = f; f = e; e = (d + T1) >>> 0; d = c; c = bb; bb = a; a = (T1 + T2) >>> 0;
      }
      h[0] = (h[0] + a) >>> 0; h[1] = (h[1] + bb) >>> 0; h[2] = (h[2] + c) >>> 0; h[3] = (h[3] + d) >>> 0;
      h[4] = (h[4] + e) >>> 0; h[5] = (h[5] + f) >>> 0; h[6] = (h[6] + gg) >>> 0; h[7] = (h[7] + hh) >>> 0;
    }
    return out32(h);
  }
  // SHA-512 / 384: 64 bit sozcukler [yuksek, dusuk] 32 bit ciftleri
)JS",
LR"JS(  var K512 = ['428a2f98d728ae22', '7137449123ef65cd', 'b5c0fbcfec4d3b2f', 'e9b5dba58189dbbc', '3956c25bf348b538', '59f111f1b605d019', '923f82a4af194f9b', 'ab1c5ed5da6d8118', 'd807aa98a3030242', '12835b0145706fbe', '243185be4ee4b28c', '550c7dc3d5ffb4e2', '72be5d74f27b896f', '80deb1fe3b1696b1', '9bdc06a725c71235', 'c19bf174cf692694', 'e49b69c19ef14ad2', 'efbe4786384f25e3', '0fc19dc68b8cd5b5', '240ca1cc77ac9c65', '2de92c6f592b0275', '4a7484aa6ea6e483', '5cb0a9dcbd41fbd4', '76f988da831153b5', '983e5152ee66dfab', 'a831c66d2db43210', 'b00327c898fb213f', 'bf597fc7beef0ee4', 'c6e00bf33da88fc2', 'd5a79147930aa725', '06ca6351e003826f', '142929670a0e6e70', '27b70a8546d22ffc', '2e1b21385c26c926', '4d2c6dfc5ac42aed', '53380d139d95b3df', '650a73548baf63de', '766a0abb3c77b2a8', '81c2c92e47edaee6', '92722c851482353b', 'a2bfe8a14cf10364', 'a81a664bbc423001', 'c24b8b70d0f89791', 'c76c51a30654be30', 'd192e819d6ef5218', 'd69906245565a910', 'f40e35855771202a', '106aa07032bbd1b8', '19a4c116b8d2d0c8', '1e376c085141ab53', '2748774cdf8eeb99', '34b0bcb5e19b48a8', '391c0cb3c5c95a63', '4ed8aa4ae3418acb', '5b9cca4f7763e373', '682e6ff3d6b2b8a3', '748f82ee5defb2fc', '78a5636f43172f60', '84c87814a1f0ab72', '8cc702081a6439ec', '90befffa23631e28', 'a4506cebde82bde9', 'bef9a3f7b2c67915', 'c67178f2e372532b', 'ca273eceea26619c', 'd186b8c721c0c207', 'eada7dd6cde0eb1e', 'f57d4f7fee6ed178', '06f067aa72176fba', '0a637dc5a2c898a6', '113f9804bef90dae', '1b710b35131c471b', '28db77f523047d84', '32caab7b40c72493', '3c9ebe0a15c9bebc', '431d67c49c100d4c', '4cc5d4becb3e42b6', '597f299cfc657e2a', '5fcb6fab3ad6faec', '6c44198c4a475817'];
  function hx(s) { return [parseInt(s.slice(0, 8), 16) >>> 0, parseInt(s.slice(8), 16) >>> 0]; }
  var K5 = K512.map(hx);
  function add(a, b) { var lo = (a[1] + b[1]) >>> 0, c = lo < a[1] ? 1 : 0; return [(a[0] + b[0] + c) >>> 0, lo]; }
  function add5(a, b, c, d, e) { return add(add(add(a, b), add(c, d)), e); }
  function rr(x, n) { if (n === 0) return x; if (n < 32) return [((x[0] >>> n) | (x[1] << (32 - n))) >>> 0, ((x[1] >>> n) | (x[0] << (32 - n))) >>> 0]; n -= 32; return n === 0 ? [x[1], x[0]] : [((x[1] >>> n) | (x[0] << (32 - n))) >>> 0, ((x[0] >>> n) | (x[1] << (32 - n))) >>> 0]; }
  function sr(x, n) { return n < 32 ? [x[0] >>> n, ((x[1] >>> n) | (x[0] << (32 - n))) >>> 0] : [0, x[0] >>> (n - 32)]; }
  function xr(a, b, c) { return [(a[0] ^ b[0] ^ (c ? c[0] : 0)) >>> 0, (a[1] ^ b[1] ^ (c ? c[1] : 0)) >>> 0]; }
  function sha512(m, init, outWords) {
    var p = pad(m, 16), w32 = words(p), h = init.map(hx), W = new Array(80);
    for (var b = 0; b < w32.length; b += 32) {
      for (var t = 0; t < 80; t++) {
        if (t < 16) W[t] = [w32[b + 2 * t], w32[b + 2 * t + 1]];
)JS",
LR"JS(        else { var s0 = xr(rr(W[t - 15], 1), rr(W[t - 15], 8), sr(W[t - 15], 7)), s1 = xr(rr(W[t - 2], 19), rr(W[t - 2], 61), sr(W[t - 2], 6)); W[t] = add(add(W[t - 16], s0), add(W[t - 7], s1)); }
      }
      var a = h[0], bb = h[1], c = h[2], d = h[3], e = h[4], f = h[5], gg = h[6], hh = h[7];
      for (t = 0; t < 80; t++) {
        var S1 = xr(rr(e, 14), rr(e, 18), rr(e, 41)), ch = [((e[0] & f[0]) ^ (~e[0] & gg[0])) >>> 0, ((e[1] & f[1]) ^ (~e[1] & gg[1])) >>> 0];
        var T1 = add5(hh, S1, ch, K5[t], W[t]);
        var S0 = xr(rr(a, 28), rr(a, 34), rr(a, 39)), mj = [((a[0] & bb[0]) ^ (a[0] & c[0]) ^ (bb[0] & c[0])) >>> 0, ((a[1] & bb[1]) ^ (a[1] & c[1]) ^ (bb[1] & c[1])) >>> 0];
        var T2 = add(S0, mj);
        hh = gg; gg = f; f = e; e = add(d, T1); d = c; c = bb; bb = a; a = add(T1, T2);
      }
      h = [add(h[0], a), add(h[1], bb), add(h[2], c), add(h[3], d), add(h[4], e), add(h[5], f), add(h[6], gg), add(h[7], hh)];
    }
    var flat = []; for (var i = 0; i < outWords; i++) { flat.push(h[i][0], h[i][1]); }
    return out32(flat);
  }
  var I512 = ['6a09e667f3bcc908', 'bb67ae8584caa73b', '3c6ef372fe94f82b', 'a54ff53a5f1d36f1', '510e527fade682d1', '9b05688c2b3e6c1f', '1f83d9abfb41bd6b', '5be0cd19137e2179'];
  var I384 = ['cbbb9d5dc1059ed8', '629a292a367cd507', '9159015a3070dd17', '152fecd8f70e5939', '67332667ffc00b31', '8eb44a8768581511', 'db0c2e0d64f98fa7', '47b5481dbefa4fa4'];
  var subtle = {
    digest: function (alg, data) {
      return new Promise(function (res) {
        var n = String(typeof alg === 'string' ? alg : alg && alg.name).toUpperCase().replace('SHA', 'SHA-').replace('SHA--', 'SHA-');
        var m = bytes(data);
        if (n === 'SHA-1') return res(sha1(m));
        if (n === 'SHA-256') return res(sha256(m));
        if (n === 'SHA-384') return res(sha512(m, I384, 6));
        if (n === 'SHA-512') return res(sha512(m, I512, 8));
        throw typeof DOMException === 'function' ? new DOMException('Algorithm: Unrecognized name', 'NotSupportedError') : new Error('NotSupportedError');
      });
    }
  };
  ['encrypt', 'decrypt', 'sign', 'verify', 'generateKey', 'deriveKey', 'deriveBits', 'importKey', 'exportKey', 'wrapKey', 'unwrapKey'].forEach(function (k) {
    subtle[k] = function () { return Promise.reject(typeof DOMException === 'function' ? new DOMException('merOS Shield: SubtleCrypto.' + k + ' henuz desteklenmiyor', 'NotSupportedError') : new Error('NotSupportedError')); };
  });
  try { Object.defineProperty(g.crypto, 'subtle', { value: subtle, configurable: true, enumerable: true }); } catch (e) { g.crypto.subtle = subtle; }
)JS",
LR"JS(  if (typeof g.SubtleCrypto === 'undefined') { var SC = function SubtleCrypto() { throw new TypeError('Illegal constructor'); }; SC.prototype = subtle; Object.defineProperty(g, 'SubtleCrypto', { value: SC, writable: true, configurable: true }); }
}).call(this); } catch (e) { try { console.error('[merOS uyumluluk paketi] bolum hatasi: ' + (e && e.stack || e)); } catch (x) {} } })();
// ---------------- Web Worker / SharedWorker (ayni is parcacigi, yalitilmis kapsam) ----------------
// Worker betigi sayfayla ayni merJS calisma ortaminda, kendi "self" kapsami icinde calisir:
// klasik betik with(self) + islev kapsami (ust duzey var'lar sayfaya sizmaz), importScripts global
// kapsamda (kutuphane var'lari ana betikten gorunur), modul worker'lar onek bildirimleriyle.
// Mesajlar her zaman eszamansiz (gorev) teslim edilir; terminate() sonrasi zamanlayicilar iptal.
(function () { try { (function () {
  'use strict';
  var NATIVE_ON = (function () { try { var t = new EventTarget(), n = 0; t.onmerx = function () { n++; }; t.dispatchEvent(new Event('merx')); return n > 0; } catch (e) { return false; } })();
  var g = globalThis;
  var loadText = g['\u0002loadScriptText'], runModule = g['\u0002runModuleSource'];
  if (typeof loadText !== 'function' || typeof g.EventTarget !== 'function') return;
  var MWKEY = '\u0002mw', reg = {}, nextId = 1;
  Object.defineProperty(g, MWKEY, { value: reg, configurable: true });
  var gSetTimeout = g.setTimeout, gClearTimeout = g.clearTimeout, gSetInterval = g.setInterval, gClearInterval = g.clearInterval;
  function later(fn) { gSetTimeout.call(g, fn, 0); }
  function fire(t, e) { t.dispatchEvent(e); if (!NATIVE_ON && typeof t['on' + e.type] === 'function') { try { t['on' + e.type](e); } catch (x) { console.error(x); } } }
  function setp(e, k, v) { if (e[k] !== v) { try { Object.defineProperty(e, k, { value: v, configurable: true, enumerable: true }); } catch (x) {} } }
  function msgEvent(data, ports, type) {
    var e;
    try { e = new MessageEvent(type || 'message', { data: data, ports: ports || [] }); } catch (x) { e = new Event(type || 'message'); }
    setp(e, 'data', data); setp(e, 'ports', ports || []); setp(e, 'origin', ''); setp(e, 'lastEventId', '');
    return e;
  }
  function errEvent(msg, file, err) {
    var line = 0, col = 0, m = err && err.stack && /:(\d+):(\d+)\)?\s*$/m.exec(String(err.stack).split('\n')[1] || '');
    if (m) { line = +m[1]; col = +m[2]; }
    var e;
    try { e = new ErrorEvent('error', { message: msg, filename: file, lineno: line, colno: col, error: err, cancelable: true }); } catch (x) { e = new Event('error', { cancelable: true }); }
    setp(e, 'message', msg); setp(e, 'filename', file); setp(e, 'lineno', line); setp(e, 'colno', col); setp(e, 'error', err);
    return e;
  }
)JS",
LR"JS(  function cloneErr(msg) { return typeof DOMException === 'function' ? new DOMException(msg, 'DataCloneError') : new Error('DataCloneError: ' + msg); }
  // Yapilandirilmis kopya: MessagePort/Blob/File kimlikleri korunur (aktarim), donguler desteklenir
  function wclone(v, memo) {
    if (v === null || (typeof v !== 'object' && typeof v !== 'function')) {
      if (typeof v === 'symbol') throw cloneErr('Symbol could not be cloned.');
      return v;
    }
    if (typeof v === 'function') throw cloneErr((v.name || 'function') + ' could not be cloned.');
    if (memo.has(v)) return memo.get(v);
    var out, i, k;
    if ((g.MessagePort && v instanceof g.MessagePort) || (g.Blob && v instanceof g.Blob) || (g.ImageBitmap && v instanceof g.ImageBitmap)) return v;
    if (Array.isArray(v)) { out = new Array(v.length); memo.set(v, out); for (i = 0; i < v.length; i++) if (i in v) out[i] = wclone(v[i], memo); return out; }
    if (v instanceof Date) { out = new Date(v.getTime()); memo.set(v, out); return out; }
    if (v instanceof RegExp) { out = new RegExp(v.source, v.flags); memo.set(v, out); return out; }
    if (v instanceof Map) { out = new Map(); memo.set(v, out); v.forEach(function (val, key) { out.set(wclone(key, memo), wclone(val, memo)); }); return out; }
    if (v instanceof Set) { out = new Set(); memo.set(v, out); v.forEach(function (val) { out.add(wclone(val, memo)); }); return out; }
    if (v instanceof ArrayBuffer || ArrayBuffer.isView(v) || v instanceof Error || (typeof ImageData === 'function' && v instanceof ImageData)) {
      out = typeof structuredClone === 'function' ? structuredClone(v) : v; memo.set(v, out); return out;
    }
    if (v instanceof Boolean || v instanceof Number || v instanceof String) { out = Object(v.valueOf()); memo.set(v, out); return out; }
    if (typeof Node === 'function' && v instanceof Node) throw cloneErr('Node object could not be cloned.');
    out = {}; memo.set(v, out);
    var ks = Object.keys(v);
    for (i = 0; i < ks.length; i++) { k = ks[i]; out[k] = wclone(v[k], memo); }
    return out;
  }
  function portsOf(transfer) {
    var t = Array.isArray(transfer) ? transfer : (transfer && Array.isArray(transfer.transfer) ? transfer.transfer : []);
    return t.filter(function (p) { return g.MessagePort && p instanceof g.MessagePort; });
  }
  function absUrl(u, base) {
    u = String(u);
    if (/^(blob|data):/i.test(u)) return u;
    try { return new URL(u, base && !/^(blob|data):/i.test(base) ? base : (g.document && document.baseURI) || g.location.href).href; } catch (e) { return u; }
  }
  function wLocation(href) {
)JS",
LR"JS(    try { var u = new URL(href); return { href: u.href, origin: u.origin, protocol: u.protocol, host: u.host, hostname: u.hostname, port: u.port, pathname: u.pathname, search: u.search, hash: u.hash, toString: function () { return u.href; } }; }
    catch (e) { return { href: href, origin: (g.location && g.location.origin) || '', protocol: String(href).split(':')[0] + ':', host: '', hostname: '', port: '', pathname: '', search: '', hash: '', toString: function () { return href; } }; }
  }

  // Kapsam (WorkerGlobalScope) kurucu/prototipleri: self instanceof WorkerGlobalScope
  var WGS = function WorkerGlobalScope() { throw new TypeError('Illegal constructor'); };
  var wproto = Object.create(g);
  WGS.prototype = wproto;
  var DWGS = function DedicatedWorkerGlobalScope() { throw new TypeError('Illegal constructor'); };
  DWGS.prototype = wproto;
  var SWGS = function SharedWorkerGlobalScope() { throw new TypeError('Illegal constructor'); };
  SWGS.prototype = wproto;

  function report(st, e) {
    var msg = e && typeof e === 'object' && 'message' in e ? (e.name || 'Error') + ': ' + e.message : String(e);
    // once worker icindeki self.onerror / 'error' dinleyicileri
    var se = errEvent(msg, st.href, e);
    try { fire(st.scope, se); } catch (x) {}
    if (se.defaultPrevented) return;
    later(function () {
      if (st.terminated) return;
      var we = errEvent('Uncaught ' + msg, st.href, e);
      var targets = st.clients ? st.clients : [st.worker];
      targets.forEach(function (t) { fire(t, we); });
      if (!we.defaultPrevented) console.error('[Worker ' + st.href + '] Uncaught ' + ((e && e.stack) || msg));
    });
  }
  function guard(st, fn, self, args) {
    if (st.terminated || st.scopeClosed) return;
    try { return fn.apply(self, args); } catch (e) { report(st, e); }
  }

  function makeScope(st, shared) {
    var s = new EventTarget();
    Object.setPrototypeOf(s, wproto);
    var on = { message: null, messageerror: null, error: null, connect: null };
    function D(k, v) { Object.defineProperty(s, k, { value: v, writable: true, configurable: true, enumerable: false }); }
    D('self', s); D('globalThis', s);
    ['window', 'document', 'top', 'parent', 'frames', 'opener', 'frameElement'].forEach(function (k) { D(k, undefined); });
    D('location', wLocation(st.href)); D('name', st.name);
    D('WorkerGlobalScope', WGS); D(shared ? 'SharedWorkerGlobalScope' : 'DedicatedWorkerGlobalScope', shared ? SWGS : DWGS);
    D('isSecureContext', !!g.isSecureContext); D('origin', (g.location && g.location.origin) || '');
    ['message', 'messageerror', 'error', 'connect'].forEach(function (t) {
      Object.defineProperty(s, 'on' + t, {
)JS",
LR"JS(        get: function () { var v = on[t]; if (v == null && st.modGet) v = st.modGet(t); return v === undefined ? null : v; },
        set: function (v) { on[t] = typeof v === 'function' || (v && typeof v === 'object') ? v : null; },
        configurable: true, enumerable: true
      });
    });
    var timers = st.timers;
    D('setTimeout', function (fn, ms) {
      var args = Array.prototype.slice.call(arguments, 2), id;
      if (typeof fn !== 'function') { var code = String(fn); fn = function () { (0, eval)(code); }; }
      id = gSetTimeout.call(g, function () { timers.delete(id); guard(st, fn, s, args); }, ms);
      timers.add(id); return id;
    });
    D('setInterval', function (fn, ms) {
      var args = Array.prototype.slice.call(arguments, 2), id;
      if (typeof fn !== 'function') return 0;
      id = gSetInterval.call(g, function () { guard(st, fn, s, args); }, ms);
      timers.add(id); return id;
    });
    D('clearTimeout', function (id) { timers.delete(id); gClearTimeout.call(g, id); });
    D('clearInterval', function (id) { timers.delete(id); gClearInterval.call(g, id); });
    D('requestAnimationFrame', function (fn) { return s.setTimeout(function () { fn(performance.now()); }, 16); });
    D('cancelAnimationFrame', function (id) { s.clearTimeout(id); });
    D('close', function () { st.scopeClosed = true; stopTimers(st); });
    if (!shared) {
      D('postMessage', function (data, transfer) {
        if (st.terminated) return;
        var c = wclone(data, new Map()), ports = portsOf(transfer);
        later(function () { if (!st.terminated) fire(st.worker, msgEvent(c, ports)); });
      });
    }
    D('importScripts', function () {
      if (st.type === 'module') throw new TypeError("Failed to execute 'importScripts' on 'WorkerGlobalScope': Module scripts don't support importScripts().");
      for (var i = 0; i < arguments.length; i++) {
        var u = absUrl(arguments[i], st.href), src;
        try { src = loadText(u); }
        catch (e) { throw typeof DOMException === 'function' ? new DOMException("Failed to execute 'importScripts' on 'WorkerGlobalScope': The script at '" + u + "' failed to load.", 'NetworkError') : e; }
        // global kapsamda: kutuphanelerin ust duzey var/function bildirimleri ana betikten gorunur
        (0, eval)('with (globalThis[' + JSON.stringify(MWKEY) + '][' + st.id + ']) {\n' + src + '\n}');
      }
    });
    return s;
  }
  function stopTimers(st) { st.timers.forEach(function (id) { gClearTimeout.call(g, id); gClearInterval.call(g, id); }); st.timers.clear(); }

  var DECL = ['self', 'globalThis', 'window', 'document', 'location', 'name', 'postMessage', 'close', 'importScripts', 'addEventListener',
)JS",
LR"JS(    'removeEventListener', 'dispatchEvent', 'setTimeout', 'setInterval', 'clearTimeout', 'clearInterval', 'requestAnimationFrame',
    'cancelAnimationFrame', 'WorkerGlobalScope', 'DedicatedWorkerGlobalScope', 'SharedWorkerGlobalScope'];
  function declaredIn(src, n) {
    return new RegExp('(?:\\b(?:var|let|const|class|function\\*?)\\s+' + n + '\\b)|(?:\\bimport\\b[^;]*?[\\s{,]' + n + '[\\s},])').test(src);
  }
  function runScript(st, src) {
    var s = st.scope;
    if (st.type === 'module') {
      if (typeof runModule !== 'function') throw new TypeError('module workers unavailable');
      var K = 'globalThis[' + JSON.stringify(MWKEY) + '][' + st.id + ']', pre = '';
      DECL.forEach(function (n) {
        if (declaredIn(src, n)) return;
        var v = n === 'window' || n === 'document' ? 'undefined' : (typeof s[n] === 'function' && n !== 'WorkerGlobalScope' && !/GlobalScope$/.test(n)) ? K + '.' + n + '.bind(' + K + ')' : K + '.' + n;
        pre += 'const ' + n + ' = ' + v + '; ';
      });
      var lets = ['onmessage', 'onmessageerror', 'onerror', 'onconnect'].filter(function (n) { return !declaredIn(src, n); });
      if (lets.length) {
        pre += 'let ' + lets.join(' = null, ') + ' = null; ';
        pre += K + "['\\u0002reg'](function (t) { switch (t) { " + lets.map(function (n) { return "case '" + n.slice(2) + "': return " + n + ';'; }).join(' ') + ' } }); ';
      }
      Object.defineProperty(s, '\u0002reg', { value: function (f) { st.modGet = f; }, configurable: true });
      if (!runModule(pre + src, st.href)) throw new SyntaxError('Worker module failed to load: ' + st.href);
      return;
    }
    var fn = new Function('__merS', 'with (__merS) {\n' + src +
      '\n;try { if (typeof onmessage === "function" && __merS.onmessage !== onmessage) __merS.onmessage = onmessage; } catch (__e) {}' +
      '\n;try { if (typeof onconnect === "function" && __merS.onconnect !== onconnect) __merS.onconnect = onconnect; } catch (__e) {}\n}');
    fn.call(s, s);
  }
  function boot(st, after) {
    function go(src) {
      if (st.terminated) return;
      st.scope = makeScope(st, !!st.clients);
      reg[st.id] = st.scope;
      try { runScript(st, src); } catch (e) { report(st, e); }
      st.ready = true;
      var q = st.queue; st.queue = [];
      q.forEach(function (f) { f(); });
      if (after) after();
    }
    function fail(e) {
      if (st.terminated) return;
      var ev = new Event('error', { cancelable: true });
      (st.clients || [st.worker]).forEach(function (t) { fire(t, ev); });
      console.error('[Worker] betik yuklenemedi: ' + st.href + (e && e.message ? ' (' + e.message + ')' : ''));
    }
)JS",
LR"JS(    if (/^(blob|data):/i.test(st.href)) later(function () { var src; try { src = loadText(st.href); } catch (e) { fail(e); return; } go(src); });
    else g.fetch(st.href).then(function (r) { if (!r.ok) throw new Error('HTTP ' + r.status); return r.text(); }).then(go, fail);
  }
  function deliver(st, target, data, ports, type) {
    var f = function () { later(function () { if (!st.terminated && !st.scopeClosed) fire(target(), msgEvent(data, ports, type)); }); };
    if (st.ready) f(); else st.queue.push(f);
  }
  function newState(href, opts, shared) {
    var type = opts && typeof opts === 'object' && opts.type === 'module' ? 'module' : 'classic';
    var name = typeof opts === 'string' ? opts : (opts && opts.name != null ? String(opts.name) : '');
    return { id: nextId++, href: href, type: type, name: name, timers: new Set(), queue: [], ready: false, terminated: false, scopeClosed: false, scope: null, worker: null, clients: shared ? [] : null, modGet: null };
  }

  var states = new WeakMap();
  var W = function Worker(url, opts) {
    if (!new.target) throw new TypeError("Failed to construct 'Worker': Please use the 'new' operator, this DOM object constructor cannot be called as a function.");
    if (arguments.length < 1) throw new TypeError("Failed to construct 'Worker': 1 argument required, but only 0 present.");
    var href = absUrl(url);
    var w = new EventTarget(); Object.setPrototypeOf(w, new.target.prototype);
    w.onmessage = null; w.onmessageerror = null; w.onerror = null;
    var st = newState(href, opts, false);
    st.worker = w; states.set(w, st);
    boot(st);
    return w;
  };
  W.prototype = Object.create(EventTarget.prototype, { constructor: { value: W, writable: true, configurable: true } });
  W.prototype.postMessage = function (data, transfer) {
    var st = states.get(this);
    if (!st) throw new TypeError('Illegal invocation');
    if (st.terminated) return;
    var c = wclone(data, new Map()), ports = portsOf(transfer);
    deliver(st, function () { return st.scope; }, c, ports);
  };
  W.prototype.terminate = function () {
    var st = states.get(this);
    if (!st || st.terminated) return;
    st.terminated = true; st.queue = []; stopTimers(st); delete reg[st.id];
  };
  Object.defineProperty(W.prototype, Symbol.toStringTag, { value: 'Worker', configurable: true });
  Object.defineProperty(g, 'Worker', { value: W, writable: true, configurable: true });

  // SharedWorker: ayni adres+ad icin tek kapsam; her istemciye MessageChannel portu
  var sharedMap = {};
  var SW = function SharedWorker(url, opts) {
    if (!new.target) throw new TypeError("Failed to construct 'SharedWorker': Please use the 'new' operator, this DOM object constructor cannot be called as a function.");
)JS",
LR"JS(    if (typeof MessageChannel !== 'function') throw new TypeError('SharedWorker unavailable');
    var href = absUrl(url), st0 = newState(href, opts, true), key = href + '\u0001' + st0.name;
    var st = sharedMap[key];
    if (!st || st.terminated || st.scopeClosed) { st = sharedMap[key] = st0; boot(st); }
    var w = new EventTarget(); Object.setPrototypeOf(w, new.target.prototype);
    w.onerror = null;
    var ch = new MessageChannel();
    Object.defineProperty(w, 'port', { value: ch.port1, enumerable: true });
    st.clients.push(w);
    deliver(st, function () { return st.scope; }, null, [ch.port2], 'connect');
    return w;
  };
  SW.prototype = Object.create(EventTarget.prototype, { constructor: { value: SW, writable: true, configurable: true } });
  Object.defineProperty(SW.prototype, Symbol.toStringTag, { value: 'SharedWorker', configurable: true });
  Object.defineProperty(g, 'SharedWorker', { value: SW, writable: true, configurable: true });
}).call(this); } catch (e) { try { console.error('[merOS uyumluluk paketi] bolum hatasi: ' + (e && e.stack || e)); } catch (x) {} } })();
// ---------------- CSSOM: <style>.sheet, document.styleSheets, insertRule/deleteRule ----------------
// emotion / styled-components / JSS (MUI, cogu React sitesi) uretimde stilleri style.sheet.insertRule ile ekler;
// .sheet olmadan uygulama hata verip bos kalir ya da stilsiz acilir. Kurallar yerel tarafa (\x02cssom) yansitilir.
(function () { try { (function () {
  'use strict';
  var g = globalThis, cssom = g['\u0002cssom'];
  if (typeof cssom !== 'function' || typeof document === 'undefined') return;
  var SS = typeof g.CSSStyleSheet === 'function' ? g.CSSStyleSheet : function CSSStyleSheet() {};
  function dex(m, n) { return typeof DOMException === 'function' ? new DOMException(m, n) : new Error(n + ': ' + m); }
  // Ust duzey kurallari ayir (yorum/dize/ayrac farkinda)
  function split(text) {
    var out = [], i = 0, n = text.length, st = -1, depth = 0;
    while (i < n) {
      var c = text[i];
      if (c === '/' && text[i + 1] === '*') { var e = text.indexOf('*/', i + 2); i = e < 0 ? n : e + 2; continue; }
      if (c === '"' || c === "'") { var j = i + 1; while (j < n && text[j] !== c) { if (text[j] === '\\') j++; j++; } i = j + 1; continue; }
      if (st < 0) { if (/\s/.test(c) || c === ';' || c === '}') { i++; continue; } st = i; }
      if (c === '{') depth++;
      else if (c === '}') { depth--; if (depth <= 0) { out.push(text.slice(st, i + 1).trim()); st = -1; depth = 0; } }
      else if (c === ';' && depth === 0) { out.push(text.slice(st, i + 1).trim()); st = -1; }
      i++;
    }
    if (st >= 0 && text.slice(st).trim()) out.push(text.slice(st).trim());
    return out;
  }
)JS",
LR"JS(  function body(t) { var a = t.indexOf('{'), b = t.lastIndexOf('}'); return a < 0 || b < a ? '' : t.slice(a + 1, b); }
  function head(t) { var a = t.indexOf('{'); return (a < 0 ? t : t.slice(0, a)).trim(); }
  function kindOf(t) {
    if (t[0] !== '@') return 1;
    var k = t.slice(1).split(/[\s({;]/)[0].toLowerCase();
    return { charset: 2, 'import': 3, media: 4, 'font-face': 5, page: 6, keyframes: 7, '-webkit-keyframes': 7, namespace: 10, supports: 12, layer: t.indexOf('{') < 0 ? 19 : 18, container: 0 }[k] || 0;
  }
  // --- CSSStyleDeclaration (kural.style) ---
  function decls(text) {
    var out = [], parts = text.split(';');
    for (var i = 0; i < parts.length; i++) {
      var p = parts[i], c = p.indexOf(':');
      if (c < 0) continue;
      var name = p.slice(0, c).trim(), val = p.slice(c + 1).trim(), pr = '';
      if (!name) continue;
      var im = /!\s*important\s*$/i.exec(val);
      if (im) { val = val.slice(0, im.index).trim(); pr = 'important'; }
      out.push([name.indexOf('--') === 0 ? name : name.toLowerCase(), val, pr]);
    }
    return out;
  }
  function Decl(rule) { this._r = rule; }
  Decl.prototype = {
    _list: function () { return decls(body(this._r._t)); },
    _write: function (l) { this._r._setText(head(this._r._t) + ' { ' + l.map(function (d) { return d[0] + ': ' + d[1] + (d[2] ? ' !important' : '') + ';'; }).join(' ') + ' }'); },
    getPropertyValue: function (n) { n = String(n); var l = this._list(); for (var i = l.length - 1; i >= 0; i--) if (l[i][0] === n || l[i][0] === n.toLowerCase()) return l[i][1]; return ''; },
    getPropertyPriority: function (n) { var l = this._list(); for (var i = l.length - 1; i >= 0; i--) if (l[i][0] === n) return l[i][2]; return ''; },
    setProperty: function (n, v, p) {
      n = String(n); if (n.indexOf('--') !== 0) n = n.toLowerCase();
      var l = this._list().filter(function (d) { return d[0] !== n; });
      if (v !== null && v !== undefined && String(v) !== '') l.push([n, String(v), p === 'important' ? 'important' : '']);
      this._write(l);
    },
    removeProperty: function (n) { var old = this.getPropertyValue(n); var l = this._list().filter(function (d) { return d[0] !== n; }); this._write(l); return old; },
    item: function (i) { var l = this._list(); return l[i] ? l[i][0] : ''; },
    get length() { return this._list().length; },
    get cssText() { return body(this._r._t).trim(); },
    set cssText(v) { this._r._setText(head(this._r._t) + ' { ' + String(v) + ' }'); }
  };
  // --- CSSRule ---
  function Rule(text, parent, sheet) { this._t = text; this._parent = parent; this._sheet = sheet; this.type = kindOf(text); }
  Rule.prototype = {
    get cssText() { return this._t; },
    set cssText(v) {},
    get parentStyleSheet() { return this._sheet; },
)JS",
LR"JS(    get parentRule() { return this._parent && this._parent instanceof Rule ? this._parent : null; },
    get selectorText() { return this.type === 1 ? head(this._t) : undefined; },
    set selectorText(v) { if (this.type === 1) this._setText(String(v) + ' {' + body(this._t) + '}'); },
    get style() { return this.type === 1 || this.type === 5 || this.type === 6 ? (this._d || (this._d = new Decl(this))) : undefined; },
    get conditionText() { return this.type === 4 || this.type === 12 || this.type === 0 ? head(this._t).replace(/^@\S+\s*/, '') : undefined; },
    get media() { if (this.type !== 4) return undefined; var t = this.conditionText; return { mediaText: t, length: 1, item: function () { return t; }, toString: function () { return t; } }; },
    get name() { return this.type === 7 || this.type === 18 ? head(this._t).replace(/^@\S+\s*/, '') : undefined; },
    get cssRules() {
      if (this.type !== 4 && this.type !== 12 && this.type !== 18 && this.type !== 0 && this.type !== 7) return undefined;
      var self = this;
      if (!this._kids || this._kidsSrc !== this._t) { this._kidsSrc = this._t; this._kids = split(body(this._t)).map(function (t) { return new Rule(t, self, self._sheet); }); }
      return list(this._kids);
    },
    insertRule: function (t, i) { var k = this.cssRules; i = i === undefined ? 0 : i >>> 0; if (i > k.length) throw dex('Index out of range', 'IndexSizeError'); this._kids.splice(i, 0, new Rule(String(t).trim(), this, this._sheet)); this._rebuild(); return i; },
    deleteRule: function (i) { var k = this.cssRules; if (i >= k.length) throw dex('Index out of range', 'IndexSizeError'); this._kids.splice(i, 1); this._rebuild(); },
    appendRule: function (t) { this.insertRule(t, this.cssRules.length); },
    _rebuild: function () { this._setText(head(this._t) + ' {\n' + this._kids.map(function (k) { return k._t; }).join('\n') + '\n}'); this._kidsSrc = this._t; },
    _setText: function (t) {
      this._t = t;
      if (this._parent instanceof Rule) { this._parent._rebuild(); return; }
      if (this._sheet) this._sheet._changed(this);
    }
  };
  function list(arr) { var l = arr.slice(); l.item = function (i) { return arr[i] || null; }; return l; }
  ['CSSRule', 'CSSStyleRule', 'CSSMediaRule', 'CSSSupportsRule', 'CSSKeyframesRule', 'CSSImportRule', 'CSSFontFaceRule', 'CSSGroupingRule', 'CSSLayerBlockRule'].forEach(function (n) {
    if (typeof g[n] !== 'function') { var F = function () { throw new TypeError('Illegal constructor'); }; F.prototype = Rule.prototype; try { Object.defineProperty(F, 'name', { value: n }); } catch (e) {} g[n] = F; }
  });
)JS",
LR"JS(  if (!g.CSSRule.STYLE_RULE) { g.CSSRule.STYLE_RULE = 1; g.CSSRule.IMPORT_RULE = 3; g.CSSRule.MEDIA_RULE = 4; g.CSSRule.FONT_FACE_RULE = 5; g.CSSRule.KEYFRAMES_RULE = 7; g.CSSRule.SUPPORTS_RULE = 12; }
  // --- Ogeye bagli stil sayfasi ---
  var SHEETS = new WeakMap();
  function OwnedSheet(owner) {
    var s = Object.create(SS.prototype);
    Object.defineProperties(s, {
      ownerNode: { value: owner }, _rules: { value: null, writable: true }, _src: { value: null, writable: true }, _cssom: { value: false, writable: true }
    });
    return s;
  }
  function ensure(s) {
    var owner = s.ownerNode;
    if (owner.localName === 'link') { if (!s._rules) s._rules = []; return s._rules; }
    var src = owner.textContent;
    if (s._rules && s._src === src) return s._rules;
    // metin degisti (ya da ilk erisim): kurallar metinden yeniden olusur, CSSOM degisiklikleri atilir
    s._src = src;
    s._rules = split(src).map(function (t) { return new Rule(t, s, s); });
    if (s._cssom) { s._cssom = false; cssom(owner, 'reset'); }
    return s._rules;
  }
  function native(s) {
    // ilk CSSOM degisikligi: tum kurallari yerel tarafa aktar (sonrakiler tekil islem)
    if (!s._cssom) { s._cssom = true; cssom(s.ownerNode, 'init', s._rules.map(function (r) { return r._t; })); return false; }
    return true;
  }
  var SP = {
    cssRules: { get: function () { return list(ensure(this)); }, configurable: true },
    rules: { get: function () { return list(ensure(this)); }, configurable: true },
    href: { get: function () { var o = this.ownerNode; return o && o.localName === 'link' ? o.href : null; }, configurable: true },
    title: { get: function () { var o = this.ownerNode; return o ? o.getAttribute('title') : null; }, configurable: true },
    type: { value: 'text/css', configurable: true },
    parentStyleSheet: { value: null, configurable: true },
    ownerRule: { value: null, configurable: true },
    media: { get: function () { var o = this.ownerNode, t = o && o.getAttribute('media') || ''; return { mediaText: t, length: t ? 1 : 0, item: function () { return t; }, toString: function () { return t; } }; }, configurable: true },
    disabled: { get: function () { return !!this._dis; }, set: function (v) { this._dis = !!v; }, configurable: true }
  };
  var SM = {
    insertRule: function (text, index) {
      var r = ensure(this);
      index = index === undefined ? 0 : index >>> 0;
      if (index > r.length) throw dex("Failed to execute 'insertRule' on 'CSSStyleSheet': The index provided (" + index + ') is larger than the maximum index (' + r.length + ').', 'IndexSizeError');
      text = String(text).trim();
)JS",
LR"JS(      if (!text || (text.indexOf('{') < 0 && !/^@(import|namespace|layer|charset)/i.test(text))) throw dex("Failed to execute 'insertRule' on 'CSSStyleSheet': Failed to parse the rule '" + text + "'.", 'SyntaxError');
      var rule = new Rule(text, this, this);
      r.splice(index, 0, rule);
      if (this.ownerNode.localName === 'style' && native(this)) cssom(this.ownerNode, 'ins', index, text);
      return index;
    },
    deleteRule: function (index) {
      var r = ensure(this);
      index = index >>> 0;
      if (index >= r.length) throw dex("Failed to execute 'deleteRule' on 'CSSStyleSheet': The index provided (" + index + ') is larger than the maximum index (' + (r.length - 1) + ').', 'IndexSizeError');
      r.splice(index, 1);
      if (this.ownerNode.localName === 'style' && native(this)) cssom(this.ownerNode, 'del', index);
    },
    addRule: function (sel, st, i) { return this.insertRule(sel + ' { ' + st + ' }', i === undefined ? this.cssRules.length : i), -1; },
    removeRule: function (i) { this.deleteRule(i === undefined ? 0 : i); },
    replaceSync: function (t) { var r = ensure(this); r.length = 0; var self = this; split(String(t)).forEach(function (x) { r.push(new Rule(x, self, self)); }); this._cssom = false; native(this); },
    replace: function (t) { this.replaceSync(t); return Promise.resolve(this); },
    _changed: function (rule) {
      var r = ensure(this), i = r.indexOf(rule);
      if (i < 0 || this.ownerNode.localName !== 'style') return;
      if (native(this)) cssom(this.ownerNode, 'set', i, rule._t);
    }
  };
  function sheetOf(el) {
    if (!el.isConnected) return null;
    if (el.localName === 'link') {
      var rel = (el.getAttribute('rel') || '').toLowerCase();
      if (rel.split(/\s+/).indexOf('stylesheet') < 0) return null;
    }
    var s = SHEETS.get(el);
    if (!s) {
      s = OwnedSheet(el);
      Object.defineProperties(s, SP);
      for (var k in SM) Object.defineProperty(s, k, { value: SM[k], writable: true, configurable: true });
      SHEETS.set(el, s);
    }
    return s;
  }
  ['HTMLStyleElement', 'HTMLLinkElement'].forEach(function (n) {
    var C = g[n];
    if (C && C.prototype && !Object.getOwnPropertyDescriptor(C.prototype, 'sheet'))
      Object.defineProperty(C.prototype, 'sheet', { get: function () { return sheetOf(this); }, configurable: true, enumerable: true });
  });
  // document.styleSheets: belge sirasiyla <style> ve <link rel=stylesheet>
  var DP = (g.Document && g.Document.prototype) || Object.getPrototypeOf(document);
  {
    // eski yer tutucu (bos dizi) belge nesnesinin kendisinde: onu da degistir
    try { delete document.styleSheets; } catch (e) {}
    Object.defineProperty(DP, 'styleSheets', {
      get: function () {
)JS",
LR"JS(        var out = [], els = this.querySelectorAll ? this.querySelectorAll('style, link[rel~="stylesheet" i]') : [];
        for (var i = 0; i < els.length; i++) { var s = sheetOf(els[i]); if (s) out.push(s); }
        out.item = function (i) { return out[i] || null; };
        return out;
      }, configurable: true, enumerable: true
    });
  }
  if (typeof g.StyleSheetList !== 'function') g.StyleSheetList = function StyleSheetList() { throw new TypeError('Illegal constructor'); };
}).call(this); } catch (e) { try { console.error('[merOS uyumluluk paketi] bolum hatasi: ' + (e && e.stack || e)); } catch (x) {} } })();
)JS",
};
// <<compat-prelude-son>>
std::wstring DomPrelude() {
    std::wstring s;
    for (const wchar_t* p : kDomPreludeParts) s += p;
    for (const wchar_t* p : kCompatPreludeParts) s += p;
    return s;
}

// ======================================================================
//  MutationObserver (DOM degisikliklerini mikro gorevde bildirir)
// ======================================================================
// flags: 1 childList, 2 attributes, 4 characterData, 8 subtree, 16 attributeOldValue, 32 characterDataOldValue

Value MODeliver(Runtime& rt, Obj*, const Value&, std::vector<Value>&) {
    rt.moScheduled = false;
    std::vector<Obj*> list;
    list.swap(rt.moPending);
    for (Obj* o : list) {
        Value q = rt.Get(Value::O(o), L"\x02q");
        if (!q.IsObj() || q.o->elems.empty()) continue;
        rt.DefineData(o, L"\x02q", Value::O(rt.NewArray(0)), false);
        Value cb = rt.Get(Value::O(o), L"\x02cb");
        if (!IsCallable(cb)) continue;
        std::vector<Value> a{q, Value::O(o)};
        try {
            rt.Call(cb, Value::O(o), a);
        } catch (JSThrow& t) {
            rt.Report(L"MutationObserver", t);
        }
    }
    return Value();
}

void MONotify(Runtime& rt, Node* target, uint8_t kind, const std::wstring& attrName, const Value& oldV,
              Node* added, Node* removed, Node* prev, Node* next) {
    if (rt.moRegs.empty() || !target) return;
    std::vector<std::pair<Obj*, bool>> hits;
    for (auto& r : rt.moRegs) {
        if (!(r.flags & kind)) continue;
        if (r.target != target && !((r.flags & 8) && ContainsLight(r.target, target))) continue;
        if (kind == 2 && !r.filter.empty() && std::find(r.filter.begin(), r.filter.end(), attrName) == r.filter.end()) continue;
        bool wantOld = kind == 2 ? (r.flags & 16) != 0 : kind == 4 ? (r.flags & 32) != 0 : false;
        bool merged = false;
        for (auto& h : hits) if (h.first == r.observer) { h.second = h.second || wantOld; merged = true; }
        if (!merged) hits.emplace_back(r.observer, wantOld);
    }
    for (auto& h : hits) {
        Obj* rec = rt.NewObject(rt.ctors.count(L"MutationRecord") ? rt.Get(Value::O(rt.ctors[L"MutationRecord"]), L"prototype").o : nullptr);
        rt.DefineData(rec, L"type", Value::S(kind == 1 ? L"childList" : kind == 2 ? L"attributes" : L"characterData"));
        rt.DefineData(rec, L"target", W(rt, target));
        std::vector<Value> ad, rm;
        if (added) ad.push_back(W(rt, added));
        if (removed) rm.push_back(W(rt, removed));
        rt.DefineData(rec, L"addedNodes", Value::O(rt.NewArrayFrom(ad)));
        rt.DefineData(rec, L"removedNodes", Value::O(rt.NewArrayFrom(rm)));
        rt.DefineData(rec, L"previousSibling", W(rt, prev));
        rt.DefineData(rec, L"nextSibling", W(rt, next));
        rt.DefineData(rec, L"attributeName", kind == 2 ? Value::S(attrName) : Value::Null_());
        rt.DefineData(rec, L"attributeNamespace", Value::Null_());
        rt.DefineData(rec, L"oldValue", h.second ? oldV : Value::Null_());
        Value q = rt.Get(Value::O(h.first), L"\x02q");
        if (!q.IsObj()) { q = Value::O(rt.NewArray(0)); rt.DefineData(h.first, L"\x02q", q, false); }
        if (q.o->elems.size() < 100000) q.o->elems.push_back(Value::O(rec));
        if (std::find(rt.moPending.begin(), rt.moPending.end(), h.first) == rt.moPending.end()) rt.moPending.push_back(h.first);
        if (!rt.moScheduled) {
            rt.moScheduled = true;
            rt.Enqueue(Value::O(rt.NewFunction(MODeliver, L"", 0)), {});
        }
    }
}

void MOChild(Runtime& rt, Node* parent, Node* added, Node* removed, Node* prev, Node* next) {
    if (rt.moRegs.empty()) return;
    MONotify(rt, parent, 1, L"", Value::Null_(), added, removed, prev, next);
}
void MOInserted(Runtime& rt, Node* n) {
    if (rt.moRegs.empty() || !n->parent) return;
    MOChild(rt, n->parent, n, nullptr, Sibling(n, -1, false), Sibling(n, 1, false));
}
void MOChar(Runtime& rt, Node* n, const std::wstring& old) {
    if (rt.moRegs.empty()) return;
    MONotify(rt, n, 4, L"", Value::S(old), nullptr, nullptr, nullptr, nullptr);
}

NATIVE(MO_observe) {
    UNUSED;
    if (!thisV.IsObj()) rt.Throw(L"TypeError", L"Illegal invocation");
    Node* t = NOpt(A(0));
    if (!t) rt.Throw(L"TypeError", L"Failed to execute 'observe' on 'MutationObserver': parameter 1 is not of type 'Node'.");
    uint8_t f = 0;
    std::vector<std::wstring> filter;
    if (A(1).IsObj()) {
        Value o = A(1);
        auto has = [&](const wchar_t* k) { return !rt.Get(o, k).IsUndef(); };
        auto tr = [&](const wchar_t* k) { return rt.Truthy(rt.Get(o, k)); };
        if (tr(L"childList")) f |= 1;
        if (tr(L"attributes")) f |= 2;
        if (tr(L"characterData")) f |= 4;
        if (tr(L"subtree")) f |= 8;
        if (tr(L"attributeOldValue")) f |= 16;
        if (tr(L"characterDataOldValue")) f |= 32;
        Value af = rt.Get(o, L"attributeFilter");
        if (!af.IsUndef()) for (auto& v : rt.IterateToList(af, 10000)) filter.push_back(ToLower(rt.ToStr(v)));
        if (!has(L"attributes") && (has(L"attributeOldValue") || has(L"attributeFilter"))) f |= 2;
        if (!has(L"characterData") && has(L"characterDataOldValue")) f |= 4;
    }
    if (!(f & 7)) rt.Throw(L"TypeError", L"Failed to execute 'observe' on 'MutationObserver': The options object must set at least one of 'attributes', 'characterData', or 'childList' to true.");
    for (auto& r : rt.moRegs) if (r.observer == thisV.o && r.target == t) { r.flags = f; r.filter = filter; return Value(); }
    MORegistration r;
    r.observer = thisV.o;
    r.target = t;
    r.flags = f;
    r.filter = filter;
    rt.moRegs.push_back(r);
    return Value();
}
NATIVE(MO_disconnect) {
    UNUSED;
    if (!thisV.IsObj()) return Value();
    auto& v = rt.moRegs;
    v.erase(std::remove_if(v.begin(), v.end(), [&](const MORegistration& r) { return r.observer == thisV.o; }), v.end());
    rt.DefineData(thisV.o, L"\x02q", Value::O(rt.NewArray(0)), false);
    return Value();
}
NATIVE(MO_takeRecords) {
    UNUSED;
    if (!thisV.IsObj()) return Value::O(rt.NewArray(0));
    Value q = rt.Get(thisV, L"\x02q");
    rt.DefineData(thisV.o, L"\x02q", Value::O(rt.NewArray(0)), false);
    return q.IsObj() ? q : Value::O(rt.NewArray(0));
}
NATIVE(MO_ctor) {
    UNUSED;
    if (!rt.nativeNewTarget) rt.Throw(L"TypeError", L"Failed to construct 'MutationObserver': Please use the 'new' operator");
    if (!IsCallable(A(0))) rt.Throw(L"TypeError", L"Failed to construct 'MutationObserver': parameter 1 is not of type 'MutationCallback'.");
    Value p = rt.Get(Value::O(rt.nativeNewTarget), L"prototype");
    Obj* o = rt.NewObject(p.IsObj() ? p.o : nullptr);
    rt.DefineData(o, L"\x02cb", A(0), false);
    rt.DefineData(o, L"\x02q", Value::O(rt.NewArray(0)), false);
    return Value::O(o);
}
void InstallMutationObserver(Runtime& rt) {
    Obj* p = rt.NewObject();
    rt.DefineMethod(p, L"observe", MO_observe, 2);
    rt.DefineMethod(p, L"disconnect", MO_disconnect, 0);
    rt.DefineMethod(p, L"takeRecords", MO_takeRecords, 0);
    Obj* c = NativeCtor(rt, L"MutationObserver", MO_ctor, p);
    rt.DefineData(rt.global, L"WebKitMutationObserver", Value::O(c), false);
    NativeCtor(rt, L"MutationRecord", Illegal_ctor, rt.NewObject());
}

Obj* MakeEvent(Runtime& rt, const std::wstring& type, bool bubbles, bool cancelable) {
    std::vector<Value> a{Value::S(type)};
    Obj* opts = rt.NewObject();
    rt.DefineData(opts, L"bubbles", Value::B(bubbles));
    rt.DefineData(opts, L"cancelable", Value::B(cancelable));
    a.push_back(Value::O(opts));
    Value e = rt.Construct(Value::O(rt.ctors[L"Event"]), a);
    rt.Put(e, L"isTrusted", Value::B(true));
    return e.o;
}

} // namespace

// data: adresi cozucu (modul yukleyici icin disa acik)
bool JsDecodeDataUrl(const std::wstring& url, std::vector<uint8_t>& out, std::wstring& mime) { return DecodeDataUrl(url, out, mime); }

// ---------------- Runtime DOM API ----------------

Obj* Runtime::WrapNode(Node* n) {
    auto it = wrappers.find(n);
    if (it != wrappers.end()) return it->second;
    Obj* proto = n->kind == Node::Text ? textProto : n->kind == Node::Doc ? documentProto
               : (n->kind == Node::Comment && commentProto) ? commentProto
               : (n->kind == Node::Shadow && shadowRootProto) ? shadowRootProto : elementProto;
    if (n->kind == Node::Elem && !tagProtos.empty()) {
        auto tp = tagProtos.find(n->name);
        if (tp != tagProtos.end()) proto = tp->second;
    }
    Obj* w = NewObject(proto);
    w->cls = Cls::Node;
    w->X().node = n;
    wrappers[n] = w;
    return w;
}

bool Runtime::DispatchEvent(Node* target, Obj* event) { return Dispatch(*this, target, event); }

// Ozel oge tepki kuyrugunu bosalt (DOM cagrisi sonunda). Ic ice cagrilar ayni dongude islenir.
void Runtime::FlushCEReactions() {
    if (ceFlushing) return;
    ceFlushing = true;
    struct G { Runtime& r; ~G() { r.ceFlushing = false; } } g{*this};
    try {
        size_t guard = 0;
        while (ceHead < ceQueue.size() && guard++ < 1000000) {
            CEReaction r = ceQueue[ceHead++];
            if (r.kind == 0) {
                if (r.node->ceState == 0) CEUpgrade(*this, r.node, CEDefFor(*this, r.node->name));
            } else {
                CEInvoke(*this, r.node, r.kind, r.name, r.oldV, r.newV);
            }
        }
    } catch (...) {
        ceQueue.clear();
        ceHead = 0;
        throw;
    }
    ceQueue.clear();
    ceHead = 0;
}

static bool RunTaskDispatch(Runtime& rt, Node* target, const std::wstring& type, bool bubbles, bool cancelable, const std::wstring& key) {
    if (!rt.doc) return true;
    bool nested = rt.inTask;
    if (!nested) rt.BeginTask();
    bool ok = true;
    try {
        Obj* ev = MakeEvent(rt, type, bubbles, cancelable);
        if (!key.empty()) rt.DefineData(ev, L"key", Value::S(key));
        if (type == L"click") { rt.DefineData(ev, L"button", Value::N(0)); rt.DefineData(ev, L"which", Value::N(1)); }
        if (type == L"click" && rt.evClientX >= 0) {
            double cx = rt.evClientX, cy = rt.evClientY;
            rt.DefineData(ev, L"clientX", Value::N(cx));
            rt.DefineData(ev, L"clientY", Value::N(cy));
            rt.DefineData(ev, L"x", Value::N(cx));
            rt.DefineData(ev, L"y", Value::N(cy));
            rt.DefineData(ev, L"pageX", Value::N(rt.evPageX));
            rt.DefineData(ev, L"pageY", Value::N(rt.evPageY));
            rt.DefineData(ev, L"screenX", Value::N(cx));
            rt.DefineData(ev, L"screenY", Value::N(cy));
            double rx = 0, ry = 0, rw = 0, rh = 0;
            if (rt.host && rt.host->NodeRect(target, rx, ry, rw, rh)) {
                rt.DefineData(ev, L"offsetX", Value::N(cx - rx));
                rt.DefineData(ev, L"offsetY", Value::N(cy - ry));
            }
        }
        ok = Dispatch(rt, target, ev);
        if (!nested) rt.RunMicrotasks();
    } catch (JSThrow& t) {
        rt.Report(L"olay: " + type, t);
    } catch (JSAbort& a) {
        if (rt.host) rt.host->Log(2, L"Olay işleyici durduruldu: " + a.reason);
        rt.microtasks.clear();
        if (nested) throw;
    }
    if (!nested) { rt.EndTask(); rt.MaybeGC(); }
    return ok;
}

bool Runtime::DispatchClick(Node* target) { return RunTaskDispatch(*this, target, L"click", true, true, L""); }
bool Runtime::DispatchClickAt(Node* target, double clientX, double clientY, double pageX, double pageY) {
    evClientX = clientX; evClientY = clientY; evPageX = pageX; evPageY = pageY;
    bool ok = RunTaskDispatch(*this, target, L"click", true, true, L"");
    evClientX = evClientY = evPageX = evPageY = -1;
    return ok;
}
bool Runtime::DispatchSimple(Node* target, const std::wstring& type, bool bubbles) { return RunTaskDispatch(*this, target, type, bubbles, true, L""); }
bool Runtime::DispatchKey(Node* target, const std::wstring& type, const std::wstring& key) { return RunTaskDispatch(*this, target, type, true, true, key); }

void Runtime::FireLoadEvents() {
    if (!doc) return;
    RunTaskDispatch(*this, doc->root.get(), L"DOMContentLoaded", true, false, L"");
    RunTaskDispatch(*this, doc->root.get(), L"readystatechange", false, false, L"");
    FireLinkLoads(nullptr);
    // window 'load'
    BeginTask();
    try {
        Obj* ev = MakeEvent(*this, L"load", false, false);
        Put(Value::O(ev), L"target", WrapNode(doc->root.get()) ? Value::O(WrapNode(doc->root.get())) : Value());
        Value onload = Get(Value::O(global), L"onload");
        if (onload.IsObj() && onload.o->IsCallable()) { std::vector<Value> a{Value::O(ev)}; Call(onload, Value::O(global), a); }
        if (global->x) {
            auto ls = global->x->listeners;
            for (auto& l : ls) {
                if (l.type != L"load") continue;
                std::vector<Value> a{Value::O(ev)};
                try { if (l.fn.IsObj() && l.fn.o->IsCallable()) Call(l.fn, Value::O(global), a); } catch (JSThrow& t) { Report(L"load", t); }
            }
        }
        RunMicrotasks();
    } catch (JSThrow& t) {
        Report(L"load", t);
    } catch (JSAbort& a) {
        if (host) host->Log(2, L"load durduruldu: " + a.reason);
        microtasks.clear();
    }
    EndTask();
    MaybeGC();
}

// <link rel=stylesheet / preload as=style> 'load' olayi. Cok yaygin "async CSS" kaliplari buna dayanir:
//   <link rel="preload" as="style" href="x.css" onload="this.rel='stylesheet'">
//   <link rel="stylesheet" href="x.css" media="print" onload="this.media='all'">
// Olay gelmezse sitenin ana CSS'i hic uygulanmaz. onlyUrl: yalnizca bu adresi yukleyen ogeler (dinamik CSS).
void Runtime::FireLinkLoads(const std::wstring* onlyUrl) {
    if (!doc) return;
    std::vector<Node*> links, st{doc->root.get()};
    while (!st.empty() && links.size() < 200) {
        Node* n = st.back(); st.pop_back();
        if (n->kind == Node::Elem && n->name == L"link") {
            const std::wstring* rel = n->Attr(L"rel");
            const std::wstring* href = n->Attr(L"href");
            if (rel && href && !linkLoadFired.count(n)) {
                std::wstring r = ToLower(*rel);
                const std::wstring* as = n->Attr(L"as");
                bool css = r.find(L"stylesheet") != std::wstring::npos ||
                           (r.find(L"preload") != std::wstring::npos && as && ToLower(*as) == L"style");
                if (css && (!onlyUrl || (host && host->Resolve(*href) == *onlyUrl))) links.push_back(n);
            }
        }
        for (size_t i = n->kids.size(); i-- > 0;) st.push_back(n->kids[i].get());
    }
    for (Node* n : links) {
        linkLoadFired.insert(n);
        RunTaskDispatch(*this, n, L"load", false, false, L"");
    }
}

void Runtime::ScriptLoaded(Node* scriptNode, bool ok) {
    RunTaskDispatch(*this, scriptNode, ok ? L"load" : L"error", false, false, L"");
}

void Runtime::AttachDocument(Document* d, Host* h) {
    doc = d;
    host = h;
    exoticGet = ExoticGet;
    exoticSet = ExoticSet;
    InstallDom(*this);
    if (doc) MediaScan(*this, doc->root.get());
}

void InstallDom(Runtime& rt) {
    Obj* g = rt.global;
    auto M = [&](Obj* o, const wchar_t* n, NativeFn f, int len) { rt.DefineMethod(o, n, f, len); };
    auto Acc = [&](Obj* o, const wchar_t* n, NativeFn get, NativeFn set) { rt.DefineAccessor(o, n, get, set); };

    // EventTarget -> Node -> (Element | Text | Document)
    rt.eventTargetProto = rt.NewObject();
    Obj* eventTargetProto = rt.eventTargetProto;
    M(eventTargetProto, L"addEventListener", ET_addEventListener, 2);
    M(eventTargetProto, L"removeEventListener", ET_removeEventListener, 2);
    M(eventTargetProto, L"dispatchEvent", ET_dispatchEvent, 1);
    rt.nodeProto = rt.NewObject(eventTargetProto);
    rt.elementProto = rt.NewObject(rt.nodeProto);
    rt.textProto = rt.NewObject(rt.nodeProto);
    rt.documentProto = rt.NewObject(rt.nodeProto);
    rt.styleProto = rt.NewObject();
    rt.classListProto = rt.NewObject();
    rt.eventProto = rt.NewObject();
    rt.storageProto = rt.NewObject();

    // window de bir EventTarget
    g->proto = eventTargetProto;
    eventTargetProto->proto = rt.objectProto;

    Obj* NP = rt.nodeProto;
    Acc(NP, L"nodeType", Node_nodeType, nullptr);
    Acc(NP, L"nodeName", Node_nodeName, nullptr);
    Acc(NP, L"nodeValue", Node_nodeValue, Node_setNodeValue);
    Acc(NP, L"data", Node_nodeValue, Node_setNodeValue);
    Acc(NP, L"textContent", Node_textContent, Node_setTextContent);
    Acc(NP, L"parentNode", Node_parentNode, nullptr);
    Acc(NP, L"parentElement", Node_parentElement, nullptr);
    Acc(NP, L"childNodes", Node_childNodes, nullptr);
    Acc(NP, L"firstChild", Node_firstChild, nullptr);
    Acc(NP, L"lastChild", Node_lastChild, nullptr);
    Acc(NP, L"nextSibling", Node_nextSibling, nullptr);
    Acc(NP, L"previousSibling", Node_previousSibling, nullptr);
    Acc(NP, L"ownerDocument", Node_ownerDocument, nullptr);
    Acc(NP, L"isConnected", Node_isConnected, nullptr);
    M(NP, L"appendChild", Node_appendChild, 1);
    M(NP, L"insertBefore", Node_insertBefore, 2);
    M(NP, L"removeChild", Node_removeChild, 1);
    M(NP, L"replaceChild", Node_replaceChild, 2);
    M(NP, L"cloneNode", Node_cloneNode, 1);
    M(NP, L"contains", Node_contains, 1);
    M(NP, L"hasChildNodes", Node_hasChildNodes, 0);
    M(NP, L"getRootNode", Node_getRootNode, 0);
    // Element ve Document ortak sorgulari NodeProto'da (DocumentFragment de kullanir)
    M(NP, L"querySelector", El_querySelector, 1);
    M(NP, L"querySelectorAll", El_querySelectorAll, 1);
    M(NP, L"getElementsByTagName", El_getElementsByTagName, 1);
    M(NP, L"getElementsByClassName", El_getElementsByClassName, 1);
    Acc(NP, L"children", El_children, nullptr);
    Acc(NP, L"childElementCount", El_childElementCount, nullptr);
    Acc(NP, L"firstElementChild", El_firstElementChild, nullptr);
    Acc(NP, L"lastElementChild", El_lastElementChild, nullptr);
    M(NP, L"append", El_append, 1);
    M(NP, L"prepend", El_prepend, 1);

    Obj* EP = rt.elementProto;
    Acc(EP, L"tagName", El_tagName, nullptr);
    Acc(EP, L"localName", El_localName, nullptr);
    Acc(EP, L"id", El_id, El_setId);
    Acc(EP, L"className", El_className, El_setClassName);
    Acc(EP, L"classList", El_classList, nullptr);
    Acc(EP, L"style", El_style, nullptr);
    Acc(EP, L"dataset", El_dataset, nullptr);
    Acc(EP, L"attributes", El_attributes, nullptr);
    Acc(EP, L"innerHTML", El_innerHTML, El_setInnerHTML);
    Acc(EP, L"outerHTML", El_outerHTML, El_setOuterHTML);
    Acc(EP, L"innerText", Node_textContent, Node_setTextContent);
    Acc(EP, L"outerText", Node_textContent, nullptr);
    Acc(EP, L"nextElementSibling", Node_nextElementSibling, nullptr);
    Acc(EP, L"previousElementSibling", Node_previousElementSibling, nullptr);
    Acc(EP, L"value", El_value, El_setValue);
    Acc(EP, L"defaultValue", El_value, nullptr);
    Acc(EP, L"checked", El_checked, El_setChecked);
    Acc(EP, L"disabled", El_disabled, El_setDisabled);
    Acc(EP, L"hidden", El_hidden, El_setHidden);
    Acc(EP, L"href", El_href, El_setHref);
    Acc(EP, L"src", El_src, El_setSrc);
    Acc(EP, L"title", El_title, El_setTitle);
    Acc(EP, L"type", El_type, El_setType);
    Acc(EP, L"name", El_name, El_setName);
    Acc(EP, L"text", El_text, Node_setTextContent);
    Acc(EP, L"form", El_form, nullptr);
    Acc(EP, L"elements", El_elements, nullptr);
    Acc(EP, L"options", El_options, nullptr);
    Acc(EP, L"selectedIndex", El_selectedIndex, nullptr);
    Acc(EP, L"contentDocument", El_contentDocument, nullptr);
    Acc(EP, L"contentWindow", El_contentWindow, nullptr);
    Acc(EP, L"offsetWidth", El_offsetWidth, nullptr);
    Acc(EP, L"offsetHeight", El_offsetHeight, nullptr);
    Acc(EP, L"clientWidth", El_offsetWidth, nullptr);
    Acc(EP, L"clientHeight", El_offsetHeight, nullptr);
    Acc(EP, L"scrollWidth", El_offsetWidth, nullptr);
    Acc(EP, L"scrollHeight", El_offsetHeight, nullptr);
    Acc(EP, L"offsetTop", El_offsetTop, nullptr);
    Acc(EP, L"offsetLeft", El_offsetLeft, nullptr);
    Acc(EP, L"offsetParent", El_offsetParent, nullptr);
    Acc(EP, L"scrollTop", El_zero, El_noop);
    Acc(EP, L"scrollLeft", El_zero, El_noop);
    M(EP, L"getAttribute", El_getAttribute, 1);
    M(EP, L"setAttribute", El_setAttribute, 2);
    M(EP, L"removeAttribute", El_removeAttribute, 1);
    M(EP, L"hasAttribute", El_hasAttribute, 1);
    M(EP, L"toggleAttribute", El_toggleAttribute, 1);
    M(EP, L"hasAttributes", El_hasAttributes, 0);
    M(EP, L"getAttributeNames", El_getAttributeNames, 0);
    M(EP, L"getAttributeNS", El_getAttribute, 2);
    M(EP, L"setAttributeNS", El_setAttribute, 3);
    M(EP, L"insertAdjacentHTML", El_insertAdjacentHTML, 2);
    M(EP, L"insertAdjacentElement", El_insertAdjacentElement, 2);
    M(EP, L"matches", El_matches, 1);
    M(EP, L"webkitMatchesSelector", El_matches, 1);
    M(EP, L"closest", El_closest, 1);
    M(EP, L"before", El_before, 1);
    M(EP, L"after", El_after, 1);
    M(EP, L"remove", El_remove, 0);
    M(EP, L"replaceWith", El_replaceWith, 1);
    M(EP, L"getBoundingClientRect", El_getBoundingClientRect, 0);
    M(EP, L"getClientRects", El_getClientRects, 0);
    M(EP, L"click", El_click, 0);
    M(EP, L"submit", El_submit, 0);
    M(EP, L"requestSubmit", El_submit, 0);
    M(EP, L"reset", El_reset, 0);
    M(EP, L"namedItem", El_namedItem, 1);
    for (const wchar_t* n : {L"focus", L"blur", L"scrollIntoView", L"scrollTo", L"scrollBy", L"select", L"setSelectionRange", L"setCustomValidity", L"reportValidity", L"releasePointerCapture", L"setPointerCapture", L"animate"})
        M(EP, n, El_noop, 0);
    M(EP, L"checkValidity", Doc_true, 0);


    // on<olay> ozellikleri (ozellik algilama icin: "onclick" in el)
    for (const wchar_t* ev : {L"click", L"dblclick", L"mousedown", L"mouseup", L"mousemove", L"mouseover", L"mouseout", L"mouseenter",
                              L"mouseleave", L"keydown", L"keyup", L"keypress", L"input", L"change", L"submit", L"reset", L"focus",
                              L"blur", L"load", L"error", L"scroll", L"resize", L"touchstart", L"touchend", L"touchmove", L"wheel",
                              L"contextmenu", L"pointerdown", L"pointerup", L"pointermove", L"pointerenter", L"pointerleave",
                              L"animationend", L"transitionend", L"select", L"abort", L"focusin", L"focusout", L"dragstart", L"drop"}) {
        rt.DefineData(NP, std::wstring(L"on") + ev, Value::Null_(), false);
        if (!g->props.Find(std::wstring(L"on") + ev)) rt.DefineData(g, std::wstring(L"on") + ev, Value::Null_(), false);
    }
    for (const wchar_t* ev : {L"beforeunload", L"unload", L"hashchange", L"popstate", L"message", L"online", L"offline", L"pageshow", L"pagehide"})
        rt.DefineData(g, std::wstring(L"on") + ev, Value::Null_(), false);

    // Text: dugum ozellikleri yeterli; Element metotlari yok
    M(rt.textProto, L"remove", El_remove, 0);
    Acc(rt.textProto, L"nextElementSibling", Node_nextElementSibling, nullptr);
    Acc(rt.textProto, L"wholeText", Node_textContent, nullptr);

    Obj* DP = rt.documentProto;
    Acc(DP, L"documentElement", Doc_documentElement, nullptr);
    Acc(DP, L"body", Doc_body, nullptr);
    Acc(DP, L"head", Doc_head, nullptr);
    Acc(DP, L"title", Doc_title, Doc_setTitle);
    Acc(DP, L"cookie", Doc_cookie, Doc_setCookie);
    Acc(DP, L"readyState", Doc_readyState, nullptr);
    Acc(DP, L"URL", Doc_URL, nullptr);
    Acc(DP, L"documentURI", Doc_URL, nullptr);
    Acc(DP, L"referrer", Doc_referrer, nullptr);
    Acc(DP, L"domain", Doc_domain, nullptr);
    Acc(DP, L"currentScript", Doc_currentScript, nullptr);
    Acc(DP, L"activeElement", Doc_activeElement, nullptr);
    Acc(DP, L"hidden", Doc_false, nullptr);
    Acc(DP, L"visibilityState", Doc_visible, nullptr);
    Acc(DP, L"characterSet", Doc_charset, nullptr);
    Acc(DP, L"charset", Doc_charset, nullptr);
    Acc(DP, L"compatMode", Doc_compat, nullptr);
    Acc(DP, L"scripts", Doc_scripts, nullptr);
    Acc(DP, L"images", Doc_images, nullptr);
    Acc(DP, L"links", Doc_links, nullptr);
    Acc(DP, L"forms", Doc_forms, nullptr);
    Acc(DP, L"location", Doc_location, Doc_setLocation);
    Acc(DP, L"defaultView", Doc_defaultView, nullptr);
    Acc(DP, L"implementation", Doc_implementation, nullptr);
    Acc(DP, L"scrollingElement", Doc_documentElement, nullptr);
    M(DP, L"createElement", Doc_createElement, 1);
    M(DP, L"createElementNS", Doc_createElementNS, 2);
    M(DP, L"createTextNode", Doc_createTextNode, 1);
    M(DP, L"createComment", Doc_createComment, 1);
    M(DP, L"createDocumentFragment", Doc_createDocumentFragment, 0);
    M(DP, L"createEvent", Doc_createEvent, 1);
    M(DP, L"importNode", Doc_importNode, 2);
    M(DP, L"adoptNode", Doc_adoptNode, 1);
    M(DP, L"createTreeWalker", Doc_createTreeWalker, 3);
    M(DP, L"createNodeIterator", Doc_createNodeIterator, 3);
    {
        Obj* nf = rt.NewObject();
        for (auto& kv : std::vector<std::pair<const wchar_t*, double>>{{L"FILTER_ACCEPT", 1}, {L"FILTER_REJECT", 2}, {L"FILTER_SKIP", 3},
                 {L"SHOW_ALL", 4294967295.0}, {L"SHOW_ELEMENT", 1}, {L"SHOW_TEXT", 4}, {L"SHOW_COMMENT", 128}, {L"SHOW_DOCUMENT", 256},
                 {L"SHOW_DOCUMENT_FRAGMENT", 1024}, {L"SHOW_PROCESSING_INSTRUCTION", 64}})
            rt.DefineData(nf, kv.first, Value::N(kv.second), false);
        rt.DefineData(rt.global, L"NodeFilter", Value::O(nf), false);
    }
    M(DP, L"getElementById", Doc_getElementById, 1);
    M(DP, L"getElementsByName", Doc_getElementsByName, 1);
    M(DP, L"write", Doc_write, 1);
    M(DP, L"writeln", Doc_writeln, 1);
    M(DP, L"open", Doc_open, 0);
    M(DP, L"close", Doc_close, 0);
    M(DP, L"hasFocus", Doc_true, 0);
    M(DP, L"execCommand", Doc_false, 0);

    // style / classList / storage prototipleri
    M(rt.styleProto, L"setProperty", Style_setProperty, 3);
    M(rt.styleProto, L"getPropertyValue", Style_getPropertyValue, 1);
    M(rt.styleProto, L"removeProperty", Style_removeProperty, 1);
    Obj* CLP = rt.classListProto;
    M(CLP, L"add", CL_add, 1); M(CLP, L"remove", CL_remove, 1); M(CLP, L"contains", CL_contains, 1);
    M(CLP, L"toggle", CL_toggle, 1); M(CLP, L"replace", CL_replace, 2); M(CLP, L"item", CL_item, 1);
    M(CLP, L"forEach", CL_forEach, 1);
    Acc(CLP, L"length", CL_length, nullptr);
    Acc(CLP, L"value", CL_value, nullptr);
    M(CLP, L"toString", CL_value, 0);
    rt.DefineData(CLP, L"\x01Symbol.iterator", Value::O(rt.NewFunction(CL_iter, L"[Symbol.iterator]", 0)), false);
    Obj* SP = rt.storageProto;
    M(SP, L"getItem", St_getItem, 1); M(SP, L"setItem", St_setItem, 2); M(SP, L"removeItem", St_removeItem, 1);
    M(SP, L"clear", St_clear, 0); M(SP, L"key", St_key, 1);
    Acc(SP, L"length", St_length, nullptr);

    // Olaylar
    Obj* EvP = rt.eventProto;
    M(EvP, L"preventDefault", Ev_preventDefault, 0);
    M(EvP, L"stopPropagation", Ev_stopPropagation, 0);
    M(EvP, L"stopImmediatePropagation", Ev_stopPropagation, 0);
    M(EvP, L"composedPath", Ev_composedPath, 0);
    M(EvP, L"initEvent", Ev_initEvent, 3);
    M(EvP, L"initCustomEvent", Ev_initEvent, 4);
    Acc(EvP, L"defaultPrevented", Ev_defaultPrevented, nullptr);
    Obj* EvC = NativeCtor(rt, L"Event", Event_ctor, EvP);
    for (const wchar_t* n : {L"CustomEvent", L"MouseEvent", L"KeyboardEvent", L"UIEvent", L"FocusEvent", L"InputEvent", L"PointerEvent", L"TouchEvent", L"MessageEvent", L"ErrorEvent", L"ProgressEvent", L"SubmitEvent"}) {
        Obj* p = rt.NewObject(EvP);
        Obj* c = NativeCtor(rt, n, Event_ctor, p);
        c->proto = EvC;
    }

    // Kurucular (instanceof icin)
    NativeCtor(rt, L"EventTarget", [](Runtime& r, Obj*, const Value&, std::vector<Value>&) -> Value {
        if (!r.nativeNewTarget) r.Throw(L"TypeError", L"Failed to construct 'EventTarget': Please use the 'new' operator");
        Value p = r.Get(Value::O(r.nativeNewTarget), L"prototype");
        Obj* o = r.NewObject(p.IsObj() ? p.o : r.eventTargetProto);
        o->X();
        return Value::O(o);
    }, eventTargetProto);
    NativeCtor(rt, L"Node", Illegal_ctor, NP);
    for (auto& kv : std::vector<std::pair<const wchar_t*, double>>{{L"ELEMENT_NODE", 1}, {L"ATTRIBUTE_NODE", 2}, {L"TEXT_NODE", 3}, {L"PROCESSING_INSTRUCTION_NODE", 7}, {L"COMMENT_NODE", 8}, {L"DOCUMENT_NODE", 9}, {L"DOCUMENT_FRAGMENT_NODE", 11}})
        rt.DefineData(rt.ctors[L"Node"], kv.first, Value::N(kv.second), false);
    NativeCtor(rt, L"Element", Illegal_ctor, EP);
    NativeCtor(rt, L"HTMLElement", HTMLElement_ctor, EP);
    InstallShadowAndCE(rt);
    InstallDomExtras(rt);
    InstallTagProtos(rt, EP);
    NativeCtor(rt, L"Audio", Audio_ctor, rt.tagProtos[L"audio"]);
    NativeCtor(rt, L"Text", Text_ctor, rt.textProto);
    rt.commentProto = rt.NewObject(rt.textProto);
    NativeCtor(rt, L"Comment", Comment_ctor, rt.commentProto);
    NativeCtor(rt, L"CDATASection", Illegal_ctor, rt.NewObject(rt.textProto));
    NativeCtor(rt, L"ProcessingInstruction", Illegal_ctor, rt.NewObject(rt.commentProto));
    NativeCtor(rt, L"CharacterData", Illegal_ctor, rt.textProto);
    NativeCtor(rt, L"Document", Illegal_ctor, DP);
    NativeCtor(rt, L"HTMLDocument", Illegal_ctor, DP);
    NativeCtor(rt, L"DocumentFragment", DocFrag_ctor, NP);
    NativeCtor(rt, L"Storage", Illegal_ctor, SP);
    NativeCtor(rt, L"Image", Image_ctor, EP);
    NativeCtor(rt, L"AbortController", AbortCtl_ctor, nullptr);

    // MediaElement sabitleri (HAVE_*, NETWORK_*)
    for (const wchar_t* cName : {L"HTMLMediaElement", L"HTMLVideoElement", L"HTMLAudioElement"}) {
        auto it = rt.ctors.find(cName);
        if (it != rt.ctors.end()) {
            Obj* c = it->second;
            rt.DefineData(c, L"HAVE_NOTHING", Value::N(0), false);
            rt.DefineData(c, L"HAVE_METADATA", Value::N(1), false);
            rt.DefineData(c, L"HAVE_CURRENT_DATA", Value::N(2), false);
            rt.DefineData(c, L"HAVE_FUTURE_DATA", Value::N(3), false);
            rt.DefineData(c, L"HAVE_ENOUGH_DATA", Value::N(4), false);
            rt.DefineData(c, L"NETWORK_EMPTY", Value::N(0), false);
            rt.DefineData(c, L"NETWORK_IDLE", Value::N(1), false);
            rt.DefineData(c, L"NETWORK_LOADING", Value::N(2), false);
            rt.DefineData(c, L"NETWORK_NO_SOURCE", Value::N(3), false);
        }
    }

    // Blob
    rt.blobProto = rt.NewObject();
    M(rt.blobProto, L"slice", BlobP_slice, 2);
    M(rt.blobProto, L"text", BlobP_text, 0);
    M(rt.blobProto, L"arrayBuffer", BlobP_arrayBuffer, 0);
    NativeCtor(rt, L"Blob", Blob_ctor, rt.blobProto);

    // Medya: HTMLMediaElement + MediaSource/SourceBuffer (js_media.cpp)
    InstallMedia(rt, EP);

    // document ve window
    Obj* docW = rt.WrapNode(rt.doc->root.get());
    rt.DefineData(g, L"document", Value::O(docW), false);
    for (const wchar_t* n : {L"window", L"self", L"top", L"parent", L"frames"}) rt.DefineData(g, n, Value::O(g), false);
    rt.DefineData(g, L"frameElement", Value::Null_(), false);
    rt.DefineData(g, L"opener", Value::Null_(), false);
    rt.DefineData(g, L"name", Value::S(L""));
    rt.DefineData(g, L"closed", Value::B(false), false);
    rt.DefineData(g, L"isSecureContext", Value::B(true), false);
    rt.DefineData(g, L"origin", Value::S(L""), false);
    Acc(g, L"innerWidth", Win_innerWidth, nullptr);
    Acc(g, L"innerHeight", Win_innerHeight, nullptr);
    Acc(g, L"outerWidth", Win_innerWidth, nullptr);
    Acc(g, L"outerHeight", Win_innerHeight, nullptr);
    rt.DefineData(g, L"devicePixelRatio", Value::N(1));
    for (const wchar_t* n : {L"scrollX", L"scrollY", L"pageXOffset", L"pageYOffset", L"screenX", L"screenY", L"screenLeft", L"screenTop"}) Acc(g, n, Win_zero, nullptr);
    for (const wchar_t* n : {L"scrollTo", L"scrollBy", L"scroll", L"focus", L"blur", L"print", L"close", L"stop", L"moveTo", L"resizeTo"}) M(g, n, Win_noop, 0);
    M(g, L"alert", Win_alert, 1);
    M(g, L"confirm", Win_confirm, 1);
    M(g, L"prompt", Win_prompt, 2);
    M(g, L"open", Win_open, 3);
    M(g, L"requestAnimationFrame", Win_rAF, 1);
    M(g, L"cancelAnimationFrame", rt.Get(Value::O(g), L"clearTimeout").o->x->native, 1);
    M(g, L"requestIdleCallback", Win_idle, 1);
    M(g, L"cancelIdleCallback", rt.Get(Value::O(g), L"clearTimeout").o->x->native, 1);
    M(g, L"getComputedStyle", Win_getComputedStyle, 1);
    M(g, L"matchMedia", Win_matchMedia, 1);
    M(g, L"writeEmbed", Win_writeEmbed, 1);

    Obj* loc = rt.NewObject();
    Acc(loc, L"href", Loc_href, Loc_setHref);
    Acc(loc, L"protocol", Loc_protocol, nullptr);
    Acc(loc, L"host", Loc_host, nullptr);
    Acc(loc, L"hostname", Loc_hostname, nullptr);
    Acc(loc, L"port", Loc_port, nullptr);
    Acc(loc, L"pathname", Loc_pathname, nullptr);
    Acc(loc, L"search", Loc_search, nullptr);
    Acc(loc, L"hash", Loc_hash, Loc_setHash);
    Acc(loc, L"origin", Loc_origin, nullptr);
    M(loc, L"assign", Loc_assign, 1);
    M(loc, L"replace", Loc_assign, 1);
    M(loc, L"reload", Loc_reload, 0);
    M(loc, L"toString", Loc_href, 0);
    Acc(g, L"location", [](Runtime& r, Obj*, const Value&, std::vector<Value>&) { return r.Get(Value::O(r.global), L"\x02loc"); }, Loc_setHref);
    rt.DefineData(g, L"\x02loc", Value::O(loc), false);

    Obj* nav = rt.NewObject();
    rt.DefineData(g, L"navigator", Value::O(nav), false);
    rt.DefineData(nav, L"userAgent", Value::S(L"Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/130.0.0.0 Safari/537.36 merOSShield/0.3"));
    rt.DefineData(nav, L"appName", Value::S(L"Netscape"));
    rt.DefineData(nav, L"appVersion", Value::S(L"5.0 (Windows)"));
    rt.DefineData(nav, L"platform", Value::S(L"Win32"));
    rt.DefineData(nav, L"vendor", Value::S(L""));
    rt.DefineData(nav, L"product", Value::S(L"Gecko"));
    std::vector<std::wstring> langs = i18n::GetLanguageList();
    std::vector<Value> langVals;
    langVals.reserve(langs.size());
    for (const auto& l : langs) langVals.push_back(Value::S(l));
    rt.DefineData(nav, L"language", Value::S(i18n::GetLanguageCode()));
    rt.DefineData(nav, L"languages", Value::O(rt.NewArrayFrom(langVals)));
    rt.DefineData(nav, L"cookieEnabled", Value::B(true));
    rt.DefineData(nav, L"onLine", Value::B(true));
    rt.DefineData(nav, L"doNotTrack", Value::S(L"1"));
    rt.DefineData(nav, L"globalPrivacyControl", Value::B(true));
    rt.DefineData(nav, L"hardwareConcurrency", Value::N(4));
    rt.DefineData(nav, L"maxTouchPoints", Value::N(0));
    rt.DefineData(nav, L"webdriver", Value::B(false));
    M(nav, L"sendBeacon", Nav_sendBeacon, 2);
    M(nav, L"javaEnabled", Doc_false, 0);
    Obj* plugins = rt.NewArray(0);
    rt.DefineData(nav, L"plugins", Value::O(plugins));
    rt.DefineData(nav, L"mimeTypes", Value::O(rt.NewArray(0)));

    Obj* clipProto = rt.NewObject();
    M(clipProto, L"writeText", Clip_writeText, 1);
    M(clipProto, L"readText", Clip_readText, 0);
    NativeCtor(rt, L"Clipboard", Illegal_ctor, clipProto);
    Obj* clip = rt.NewObject(clipProto);
    rt.DefineData(nav, L"clipboard", Value::O(clip), false);

    Obj* cryptoProto = rt.NewObject();
    M(cryptoProto, L"randomUUID", Crypto_randomUUID, 0);
    M(cryptoProto, L"getRandomValues", Crypto_getRandomValues, 1);
    NativeCtor(rt, L"Crypto", Illegal_ctor, cryptoProto);
    Obj* cryptoObj = rt.NewObject(cryptoProto);
    rt.DefineData(g, L"crypto", Value::O(cryptoObj), false);

    Obj* scr = rt.NewObject();
    rt.DefineData(g, L"screen", Value::O(scr), false);
    double vw = 1280, vh = 800;
    if (rt.host) rt.host->ViewportSize(vw, vh);
    for (const wchar_t* n : {L"width", L"availWidth"}) rt.DefineData(scr, n, Value::N(std::max(vw, 1280.0)));
    for (const wchar_t* n : {L"height", L"availHeight"}) rt.DefineData(scr, n, Value::N(std::max(vh, 800.0)));
    rt.DefineData(scr, L"colorDepth", Value::N(24));
    rt.DefineData(scr, L"pixelDepth", Value::N(24));

    Obj* hist = rt.NewObject();
    rt.DefineData(g, L"history", Value::O(hist), false);
    rt.DefineData(hist, L"length", Value::N(1));
    rt.DefineData(hist, L"state", Value::Null_());
    rt.DefineData(hist, L"scrollRestoration", Value::S(L"auto"));
    M(hist, L"pushState", Hist_pushState, 3);
    M(hist, L"replaceState", Hist_pushState, 3);
    M(hist, L"back", Hist_back, 0);
    M(hist, L"forward", Hist_forward, 0);
    M(hist, L"go", Hist_go, 1);

    for (int k = 0; k < 2; k++) {
        Obj* st = rt.NewObject(SP);
        st->cls = Cls::Storage;
        st->X().num = k;
        rt.DefineData(g, k ? L"sessionStorage" : L"localStorage", Value::O(st), false);
    }

    Obj* perf = rt.NewObject();
    rt.DefineData(g, L"performance", Value::O(perf), false);
    M(perf, L"now", Perf_now, 0);
    rt.DefineData(perf, L"timeOrigin", Value::N(0));
    for (const wchar_t* n : {L"mark", L"measure", L"clearMarks", L"clearMeasures"}) M(perf, n, Win_noop, 1);
    for (const wchar_t* n : {L"getEntriesByType", L"getEntriesByName", L"getEntries"}) M(perf, n, Perf_entries, 1);
    Obj* timing = rt.NewObject();
    rt.DefineData(timing, L"navigationStart", Value::N(0));
    rt.DefineData(perf, L"timing", Value::O(timing));

    // Gozlemciler
    InstallMutationObserver(rt);
    for (const wchar_t* n : {L"ResizeObserver", L"IntersectionObserver", L"PerformanceObserver"}) {
        Obj* p = rt.NewObject();
        std::wstring nm(n);
        M(p, L"observe", nm == L"IntersectionObserver" ? IO_observe : nm == L"ResizeObserver" ? RO_observe : Win_noop, 2);
        M(p, L"unobserve", Win_noop, 1);
        M(p, L"disconnect", Win_noop, 0);
        M(p, L"takeRecords", Obs_takeRecords, 0);
        NativeCtor(rt, n, Obs_ctor, p);
    }

    Obj* uspP = rt.NewObject();
    M(uspP, L"get", USP_get, 1); M(uspP, L"getAll", USP_getAll, 1); M(uspP, L"has", USP_has, 1);
    M(uspP, L"append", USP_append, 2); M(uspP, L"delete", USP_delete, 1); M(uspP, L"set", USP_set, 2);
    M(uspP, L"toString", USP_toString, 0); M(uspP, L"forEach", USP_forEach, 1); M(uspP, L"entries", USP_entries, 0);
    rt.DefineData(uspP, L"\x01Symbol.iterator", Value::O(rt.NewFunction(USP_entries, L"[Symbol.iterator]", 0)), false);
    NativeCtor(rt, L"URLSearchParams", USP_ctor, uspP);
    Obj* urlP = rt.NewObject();
    M(urlP, L"toString", URL_toString, 0);
    M(urlP, L"toJSON", URL_toString, 0);
    Obj* urlCtor = NativeCtor(rt, L"URL", URL_ctor, urlP);
    M(urlCtor, L"createObjectURL", URL_createObjectURL, 1);
    M(urlCtor, L"revokeObjectURL", URL_revokeObjectURL, 1);
    rt.DefineData(g, L"webkitURL", Value::O(urlCtor), false);


    // Headers
    Obj* headersProto = rt.NewObject();
    M(headersProto, L"append", Headers_append, 2);
    M(headersProto, L"set", Headers_set, 2);
    M(headersProto, L"get", Headers_get, 1);
    M(headersProto, L"has", Headers_has, 1);
    M(headersProto, L"delete", Headers_delete, 1);
    M(headersProto, L"forEach", Headers_forEach, 1);
    M(headersProto, L"entries", Headers_entries, 0);
    rt.DefineData(headersProto, L"\x01Symbol.iterator", Value::O(rt.NewFunction(Headers_entries, L"[Symbol.iterator]", 0)), false);
    NativeCtor(rt, L"Headers", Headers_ctor, headersProto);

    // Response
    Obj* responseProto = rt.NewObject();
    M(responseProto, L"text", Response_text, 0);
    M(responseProto, L"json", Response_json, 0);
    M(responseProto, L"blob", Response_blob, 0);
    M(responseProto, L"arrayBuffer", Response_arrayBuffer, 0);
    M(responseProto, L"clone", Response_clone, 0);
    NativeCtor(rt, L"Response", Response_ctor, responseProto);

    // Request
    Obj* requestProto = rt.NewObject();
    NativeCtor(rt, L"Request", Request_ctor, requestProto);

    // fetch
    M(g, L"fetch", Win_fetch, 2);
    M(g, L"\x02loadScriptText", Win_loadScriptText, 1);
    M(g, L"\x02" L"cssom", Win_cssom, 4);
    M(g, L"\x02runModuleSource", Win_runModuleSource, 2);
    M(g, L"\x02wsOpen", Win_wsOpen, 3);
    M(g, L"\x02wsSend", Win_wsSend, 2);
    M(g, L"\x02wsClose", Win_wsClose, 3);
    M(g, L"\x02wsAbort", Win_wsAbort, 1);

    // XMLHttpRequest
    Obj* xhrProto = rt.NewObject(rt.eventTargetProto);
    M(xhrProto, L"open", XHR_open, 3);
    M(xhrProto, L"setRequestHeader", XHR_setRequestHeader, 2);
    M(xhrProto, L"send", XHR_send, 1);
    M(xhrProto, L"abort", XHR_abort, 0);
    M(xhrProto, L"getAllResponseHeaders", XHR_getAllResponseHeaders, 0);
    M(xhrProto, L"getResponseHeader", XHR_getResponseHeader, 1);
    M(xhrProto, L"overrideMimeType", XHR_overrideMimeType, 1);

    for (auto& kv : std::vector<std::pair<const wchar_t*, double>>{
             {L"UNSENT", 0}, {L"OPENED", 1}, {L"HEADERS_RECEIVED", 2}, {L"LOADING", 3}, {L"DONE", 4}}) {
        rt.DefineData(xhrProto, kv.first, Value::N(kv.second), false);
    }

    Obj* xhrCtor = NativeCtor(rt, L"XMLHttpRequest", XHR_ctor, xhrProto);
    for (auto& kv : std::vector<std::pair<const wchar_t*, double>>{
             {L"UNSENT", 0}, {L"OPENED", 1}, {L"HEADERS_RECEIVED", 2}, {L"LOADING", 3}, {L"DONE", 4}}) {
        rt.DefineData(xhrCtor, kv.first, Value::N(kv.second), false);
    }

    // Saf JS tamamlayicilar (Selection, document.fonts, CSS.escape, WeakRef ...)
    rt.RunScript(DomPrelude(), L"merOS-baslangic");
}

// js_media.cpp icin: duz nesneye (MediaSource, SourceBuffer) olay gonder (gorev olarak; hatalar raporlanir)
void JsDispatchObj(Runtime& rt, Obj* target, const std::wstring& type) {
    bool nested = rt.inTask;
    if (!nested) rt.BeginTask();
    try {
        DispatchSimpleToObj(rt, target, type);
        if (!nested) rt.RunMicrotasks();
    } catch (JSThrow& t) {
        rt.Report(L"olay: " + type, t);
    } catch (JSAbort& a) {
        if (rt.host) rt.host->Log(2, L"Olay işleyici durduruldu: " + a.reason);
        rt.microtasks.clear();
        if (nested) throw;
    }
    if (!nested) rt.EndTask();
}
Obj* JsNativeCtor(Runtime& rt, const wchar_t* name, NativeFn fn, Obj* proto) { return NativeCtor(rt, name, fn, proto); }

} // namespace js
} // namespace mer
