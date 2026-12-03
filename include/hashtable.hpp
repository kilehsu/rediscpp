#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdlib>

// ptr must point to member in a live object of the given standard-layout type.
#define container_of(ptr, type, member)                                        \
    reinterpret_cast<type*>(reinterpret_cast<std::byte*>(ptr) -                \
                            offsetof(type, member))

constexpr std::size_t K_MAX_LOAD_FACTOR = 8;
constexpr std::size_t K_REHASHING_WORK = 128;

struct HNode {
    HNode* next;
    std::uint64_t hcode = 0; // hash value
};

struct HTab {
    HNode** tab = nullptr; // array of slots;
    std::size_t mask = 0;  // power of 2 array size 2^n - 1
    std::size_t size = 0;  // num keys
};

struct HMap {
    HTab newer;
    HTab older;
    std::size_t migrate_pos = 0;
};

inline void hm_help_rehashing(HMap* hmap);

inline void h_init(HTab* htab, std::size_t n) {
    assert(n > 0 &&
           ((n - 1) & n) ==
               0); // make sure n is power of 2 powers of 2 will always reside 1
                   // bit further to the left assuming MSB is left
    htab->tab = static_cast<HNode**>(calloc(n, sizeof(HNode*)));
    htab->mask = n - 1;
    htab->size = 0;
}

inline void h_insert(HTab* htab, HNode* node) {
    std::size_t pos = node->hcode & htab->mask; // hcode % n;
    HNode* next = htab->tab[pos]; // get head of the bucket we go into
    node->next = next;
    htab->tab[pos] = node;
    ++(htab->size);
}

inline HNode** h_lookup(HTab* htab, HNode* key, bool (*eq)(HNode*, HNode*)) {
    if (!htab->tab) {
        return nullptr;
    }

    std::size_t pos = key->hcode & htab->mask;
    HNode** from = &htab->tab[pos];
    for (HNode* cur; (cur = *from) != NULL; from = &cur->next) {
        if (cur->hcode == key->hcode && eq(cur, key)) {
            return from; // why don't we return cur? This relates to deletion
            // we need the address of the pointer to delete it
        }
    }

    return nullptr;
}

inline HNode* h_detach(HTab* htab, HNode** from) {
    HNode* node = *from;
    *from = node->next; // update incoming ptr to target
    --(htab->size);
    return node;
}

inline void hm_trigger_rehashing(HMap* hmap) {
    hmap->older = hmap->newer;
    h_init(&hmap->newer, (hmap->newer.mask + 1) * 2);
    hmap->migrate_pos = 0;
}

inline HNode* hm_lookup(HMap* hmap, HNode* key, bool (*eq)(HNode*, HNode*)) {
    hm_help_rehashing(hmap);
    HNode** from = h_lookup(&hmap->newer, key, eq);
    if (!from) {
        from = h_lookup(&hmap->older, key, eq);
    }
    return from ? *from : nullptr;
}
inline void hm_insert(HMap* hmap, HNode* node) {
    hm_help_rehashing(hmap);
    if (!hmap->newer.tab) {
        h_init(&hmap->newer, 4);
    }

    h_insert(&hmap->newer, node);
    if (!hmap->older.tab) {
        std::size_t shreshold = (hmap->newer.mask + 1) * K_MAX_LOAD_FACTOR;
        if (hmap->newer.size >= shreshold) {
            hm_trigger_rehashing(hmap);
        }
    }
}
inline HNode* hm_delete(HMap* hmap, HNode* key, bool (*eq)(HNode*, HNode*)) {
    if (HNode** from = h_lookup(&hmap->newer, key, eq)) {
        return h_detach(&hmap->newer, from);
    }
    if (HNode** from = h_lookup(&hmap->older, key, eq)) {
        return h_detach(&hmap->older, from);
    }
    return nullptr;
}

inline void hm_help_rehashing(HMap* hmap) {
    std::size_t nwork = 0;
    while (nwork < K_REHASHING_WORK && hmap->older.size > 0) {
        HNode** from = &hmap->older.tab[hmap->migrate_pos];
        if (!*from) {
            hmap->migrate_pos++;
            continue;
        }

        h_insert(&hmap->newer, h_detach(&hmap->older, from));
        ++nwork;
    }

    if (hmap->older.size == 0 && hmap->older.tab) {
        free(hmap->older.tab);
        hmap->older = HTab{};
    }
}
