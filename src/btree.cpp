#include "btree.h"

#include <algorithm>
#include <cstring>

#include "bytes.h"
#include "error.h"

namespace {
constexpr uint8_t kLeaf = 1, kInterior = 2;
constexpr size_t kHeader = 8;
constexpr size_t kMaxHeight = 32;

[[noreturn]] void corrupt() { throw DbError("database corrupt: invalid tree page"); }

// Reads a page without copying it. Checks bounds so a corrupt file cannot make us read outside the page.
struct PageView {
    const uint8_t* p;
    explicit PageView(const Page& page) : p(page.bytes) {
        if ((p[0] != kLeaf && p[0] != kInterior) || kHeader + 2 * count() > kPageSize) corrupt();
    }
    bool leaf() const { return p[0] == kLeaf; }
    size_t count() const { return getU16(p + 2); }
    PageId link() const { return getU32(p + 4); }

    std::pair<std::string_view, std::string_view> entry(size_t i) const {
        const size_t at = getU16(p + kHeader + 2 * i);
        if (at + 4 > kPageSize) corrupt();
        const size_t keyLength = getU16(p + at), valueLength = getU16(p + at + 2);
        if (at + 4 + keyLength + valueLength > kPageSize) corrupt();
        const char* data = reinterpret_cast<const char*>(p + at + 4);
        return {{data, keyLength}, {data + keyLength, valueLength}};
    }
    std::string_view key(size_t i) const { return entry(i).first; }

    // 0 = leftmost child, i = child of entry (i-1)
    PageId child(size_t i) const {
        if (i == 0) return link();
        const std::string_view v = entry(i - 1).second;
        if (v.size() != 4) corrupt();
        return getU32(reinterpret_cast<const uint8_t*>(v.data()));
    }

    // Binary search: position of the first entry whose key is >= key
    size_t lowerBound(std::string_view key) const {
        size_t low = 0, high = count();
        while (low < high) {
            const size_t middle = (low + high) / 2;
            if (this->key(middle) < key) low = middle + 1;
            else high = middle;
        }
        return low;
    }
    size_t childFor(std::string_view key) const {
        const size_t i = lowerBound(key);
        return i < count() && this->key(i) == key ? i + 1 : i;
    }
};

// In-memory form of a page being modified: unpack, change, write back.
struct Entry { std::string key, value; };
struct Node {
    bool leaf = true;
    PageId link = 0;
    std::vector<Entry> entries;

    size_t size() const {
        size_t total = kHeader;
        for (const Entry& e : entries) total += entrySize(e);
        return total;
    }
    static size_t entrySize(const Entry& e) { return 2 + 4 + e.key.size() + e.value.size(); }
};

Node load(Pager& pager, PageId id) {
    const auto page = pager.read(id);
    const PageView view(*page);
    Node n;
    n.leaf = view.leaf();
    n.link = view.link();
    n.entries.reserve(view.count() + 1);
    for (size_t i = 0; i < view.count(); i++) {
        const auto [key, value] = view.entry(i);
        n.entries.push_back({std::string(key), std::string(value)});
    }
    return n;
}

void save(Pager& pager, PageId id, const Node& n) {
    const auto page = pager.write(id);
    *page = Page{};
    uint8_t* p = page->bytes;
    p[0] = n.leaf ? kLeaf : kInterior;
    putU16(p + 2, static_cast<uint16_t>(n.entries.size()));
    putU32(p + 4, n.link);
    size_t at = kHeader + 2 * n.entries.size();
    for (size_t i = 0; i < n.entries.size(); i++) {
        const Entry& e = n.entries[i];
        putU16(p + kHeader + 2 * i, static_cast<uint16_t>(at));
        putU16(p + at, static_cast<uint16_t>(e.key.size()));
        putU16(p + at + 2, static_cast<uint16_t>(e.value.size()));
        std::memcpy(p + at + 4, e.key.data(), e.key.size());
        std::memcpy(p + at + 4 + e.key.size(), e.value.data(), e.value.size());
        at += 4 + e.key.size() + e.value.size();
    }
}

std::string encodeChild(PageId id) {
    uint8_t b[4];
    putU32(b, id);
    return std::string(reinterpret_cast<const char*>(b), 4);
}
PageId decodeChild(const std::string& s) {
    if (s.size() != 4) corrupt();
    return getU32(reinterpret_cast<const uint8_t*>(s.data()));
}
}  // namespace

PageId BTree::create(Pager& pager) {
    const PageId id = pager.allocate();
    save(pager, id, Node{});
    return id;
}

// Descends from the root to the leaf that should hold the key. Optionally records the path.
PageId BTree::descend(std::string_view key, std::vector<Step>* path) {
    PageId id = root_;
    for (size_t depth = 0; depth < kMaxHeight; depth++) {
        const auto page = pager_.read(id);
        const PageView view(*page);
        if (view.leaf()) return id;
        const size_t child = view.childFor(key);
        if (path) path->push_back({id, child});
        id = view.child(child);
    }
    corrupt();
}

std::optional<std::string> BTree::get(std::string_view key) {
    const auto page = pager_.read(descend(key, nullptr));
    const PageView view(*page);
    const size_t i = view.lowerBound(key);
    if (i == view.count() || view.key(i) != key) return std::nullopt;
    return std::string(view.entry(i).second);
}

std::optional<std::string> BTree::lastKey() {
    PageId id = root_;
    for (size_t depth = 0; depth < kMaxHeight; depth++) {
        const auto page = pager_.read(id);
        const PageView view(*page);
        if (!view.leaf()) {
            id = view.child(view.count());
            continue;
        }
        if (view.count() == 0) return std::nullopt;
        return std::string(view.key(view.count() - 1));
    }
    corrupt();
}

void BTree::put(std::string_view key, std::string_view value) {
    if (key.size() + value.size() > kMaxEntry)
        throw DbError("entry too large: " + std::to_string(key.size() + value.size()) + " bytes, the limit is " +
                      std::to_string(kMaxEntry));
    std::vector<Step> path;
    PageId id = descend(key, &path);
    Node node = load(pager_, id);
    const auto at = std::lower_bound(node.entries.begin(), node.entries.end(), key,
                                     [](const Entry& e, std::string_view k) { return e.key < k; });
    if (at != node.entries.end() && at->key == key) at->value = value;
    else node.entries.insert(at, {std::string(key), std::string(value)});
    // Splitting in the middle during ascending inserts would leave pages half empty.
    const bool appending = node.link == 0 && node.entries.back().key == key;

    while (node.size() > kPageSize) {
        // Split point: stop once the left half exceeds half of the total size.
        size_t split = 0;
        if (node.leaf && appending) {
            split = node.entries.size() - 1;
        } else {
            const size_t half = node.size() / 2;
            for (size_t used = kHeader; used < half; split++) used += Node::entrySize(node.entries[split]);
            split = std::clamp<size_t>(split, 1, node.entries.size() - (node.leaf ? 1 : 2));
        }

        Node right;
        right.leaf = node.leaf;
        const std::string separator = node.entries[split].key;
        const PageId rightId = pager_.allocate();
        if (node.leaf) {
            right.entries.assign(node.entries.begin() + split, node.entries.end());
            right.link = node.link;
            node.link = rightId;
        } else {
            // In an interior node the middle key moves up and does not stay in the right node.
            right.link = decodeChild(node.entries[split].value);
            right.entries.assign(node.entries.begin() + split + 1, node.entries.end());
        }
        node.entries.resize(split);
        save(pager_, rightId, right);

        if (path.empty()) {
            // The root was split. Its contents move to a new page so the root page number never changes.
            const PageId leftId = pager_.allocate();
            save(pager_, leftId, node);
            node = Node{false, leftId, {{separator, encodeChild(rightId)}}};
            break;
        }
        save(pager_, id, node);
        const Step parent = path.back();
        path.pop_back();
        id = parent.page;
        node = load(pager_, id);
        node.entries.insert(node.entries.begin() + parent.child, {separator, encodeChild(rightId)});
    }
    save(pager_, id, node);
}

bool BTree::remove(std::string_view key) {
    std::vector<Step> path;
    const PageId id = descend(key, &path);
    Node node = load(pager_, id);
    const auto at = std::lower_bound(node.entries.begin(), node.entries.end(), key,
                                     [](const Entry& e, std::string_view k) { return e.key < k; });
    if (at == node.entries.end() || at->key != key) return false;
    node.entries.erase(at);
    if (node.entries.empty() && !path.empty()) unlinkEmptyLeaf(id, node.link, std::move(path));
    else save(pager_, id, node);
    return true;
}

// Removes an emptied leaf from the tree. Underfull pages are not merged; only empty ones are removed.
void BTree::unlinkEmptyLeaf(PageId leaf, PageId next, std::vector<Step> path) {
    // 1. The left neighbour must now point to the leaf after the removed one.
    for (auto step = path.rbegin(); step != path.rend(); ++step) {
        if (step->child == 0) continue;
        PageId id = PageView(*pager_.read(step->page)).child(step->child - 1);
        Node left = load(pager_, id);
        while (!left.leaf) {
            id = left.entries.empty() ? left.link : decodeChild(left.entries.back().value);
            left = load(pager_, id);
        }
        left.link = next;
        save(pager_, id, left);
        break;
    }

    // 2. Remove the page from its parent. If the parent has no children left, remove it too.
    PageId gone = leaf;
    while (true) {
        const Step step = path.back();
        path.pop_back();
        Node parent = load(pager_, step.page);
        if (parent.entries.empty() && !path.empty()) {
            pager_.release(gone);
            gone = step.page;
            continue;
        }
        if (parent.entries.empty()) {
            parent = Node{};  // the root lost its last child, the tree is empty
        } else if (step.child == 0) {
            parent.link = decodeChild(parent.entries.front().value);
            parent.entries.erase(parent.entries.begin());
        } else {
            parent.entries.erase(parent.entries.begin() + (step.child - 1));
        }
        pager_.release(gone);
        save(pager_, step.page, parent);
        break;
    }

    // 3. If the root has a single child left, make the tree one level shorter.
    Node root = load(pager_, root_);
    while (!root.leaf && root.entries.empty()) {
        const PageId only = root.link;
        root = load(pager_, only);
        save(pager_, root_, root);
        pager_.release(only);
    }
}

void BTree::destroy() {
    std::vector<PageId> pages;
    check([&](PageId id) { pages.push_back(id); });
    for (PageId id : pages) pager_.release(id);
}

BTree::Cursor BTree::seek(std::string_view key) {
    Cursor c;
    c.pager_ = &pager_;
    c.page_ = pager_.read(descend(key, nullptr));
    c.index_ = PageView(*c.page_).lowerBound(key);
    c.skipToEntry();
    return c;
}

std::string_view BTree::Cursor::key() const { return PageView(*page_).key(index_); }
std::string_view BTree::Cursor::value() const { return PageView(*page_).entry(index_).second; }
void BTree::Cursor::next() {
    index_++;
    skipToEntry();
}
// Moves to the next leaf when the end of the current one is reached.
void BTree::Cursor::skipToEntry() {
    while (page_ && index_ >= PageView(*page_).count()) {
        const PageId next = PageView(*page_).link();
        page_ = next == 0 ? nullptr : pager_->read(next);
        index_ = 0;
    }
}

void BTree::check(const std::function<void(PageId)>& onPage) {
    int leafDepth = -1;
    std::vector<PageId> leaves;
    checkNode(root_, 0, nullptr, nullptr, leafDepth, leaves, onPage);
    for (size_t i = 0; i < leaves.size(); i++) {
        const PageId expected = i + 1 < leaves.size() ? leaves[i + 1] : 0;
        if (load(pager_, leaves[i]).link != expected) corrupt();
    }
}

void BTree::checkNode(PageId id, int depth, const std::string* low, const std::string* high, int& leafDepth,
                      std::vector<PageId>& leaves, const std::function<void(PageId)>& onPage) {
    if (depth >= static_cast<int>(kMaxHeight)) corrupt();
    onPage(id);
    const Node n = load(pager_, id);
    for (size_t i = 0; i < n.entries.size(); i++) {
        const std::string& key = n.entries[i].key;
        if (i > 0 && !(n.entries[i - 1].key < key)) corrupt();
        if ((low && key < *low) || (high && key >= *high)) corrupt();
    }
    if (n.leaf) {
        if (leafDepth == -1) leafDepth = depth;
        if (leafDepth != depth || (n.entries.empty() && depth > 0)) corrupt();  // all leaves are at the same depth
        leaves.push_back(id);
        return;
    }
    for (size_t i = 0; i <= n.entries.size(); i++) {
        const PageId child = i == 0 ? n.link : decodeChild(n.entries[i - 1].value);
        const std::string* childLow = i == 0 ? low : &n.entries[i - 1].key;
        const std::string* childHigh = i == n.entries.size() ? high : &n.entries[i].key;
        checkNode(child, depth + 1, childLow, childHigh, leafDepth, leaves, onPage);
    }
}
