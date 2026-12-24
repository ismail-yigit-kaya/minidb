#pragma once
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "pager.h"

constexpr size_t kMaxEntry = 900;  // key + value limit; at least 4 entries fit in a page

// B+ tree that keeps byte-string keys in order. Used for both tables and indexes.
//
// Page: type (1) | unused (1) | entry count (2) | link (4) | entry offsets (2 each) | entries
// Entry: key length (2) | value length (2) | key | value
// In a leaf, link = next leaf. In an interior node, link = leftmost child and value = child page number;
// the child of an entry holds keys greater than or equal to that entry's key.
class BTree {
public:
    static PageId create(Pager& pager);
    BTree(Pager& pager, PageId root) : pager_(pager), root_(root) {}

    void put(std::string_view key, std::string_view value);  // overwrites an existing entry
    bool remove(std::string_view key);
    std::optional<std::string> get(std::string_view key);
    std::optional<std::string> lastKey();
    void destroy();  // releases all pages

    // Checks the tree invariants and reports every page it uses. Throws DbError if corrupt.
    void check(const std::function<void(PageId)>& onPage);

    // Ordered traversal. Do not modify the tree while iterating.
    class Cursor {
    public:
        bool valid() const { return page_ != nullptr; }
        std::string_view key() const;
        std::string_view value() const;
        void next();

    private:
        friend class BTree;
        Pager* pager_ = nullptr;
        std::shared_ptr<const Page> page_;
        size_t index_ = 0;
        void skipToEntry();
    };
    Cursor seek(std::string_view key);  // first entry whose key is >= key
    Cursor first() { return seek({}); }

private:
    struct Step { PageId page; size_t child; };
    Pager& pager_;
    PageId root_;

    PageId descend(std::string_view key, std::vector<Step>* path);
    void unlinkEmptyLeaf(PageId leaf, PageId next, std::vector<Step> path);
    void checkNode(PageId id, int depth, const std::string* low, const std::string* high, int& leafDepth,
                   std::vector<PageId>& leaves, const std::function<void(PageId)>& onPage);
};
