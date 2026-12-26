#include "component_management.h"

#include <cassert>
#include <initializer_list>

static Component component(std::initializer_list<unsigned> vars,
                           std::initializer_list<unsigned> clauses) {
  Component c;
  for (auto v : vars)
    c.addVar(v);
  c.closeVariableData();
  for (auto id : clauses)
    c.addCl(id);
  c.closeClauseData();
  return c;
}

static void consecutiveIds() {
  using Key = PackedComponent<double>;
  Key::adjustPackSize(15, 15);
  auto c = component({1, 2, 3, 4, 5, 6, 7, 8}, {2, 3, 4, 5, 6, 7, 8, 9});
  Key key(c);
  // 27 header and first-ID bits. Both gap streams take zero bits.
  assert(key.data_size() == 1);
  assert(key.num_variables() == 8);
}

static void countAcrossWords() {
  using Key = PackedComponent<double>;
  Key::adjustPackSize(1u << 30, 0);
  auto c = component({1, 2}, {});
  Key key(c);
  assert(key.num_variables() == 2);
}

template <typename TProb>
static void packedKeys() {
  using Key = PackedComponent<TProb>;
  Key::adjustPackSize(255, 255);
  // A variable-only header uses 9 + 8 + 5 + 8 = 30 bits.
  auto exact = component({1, 4}, {});
  auto wide = component({1, 6}, {});
  auto narrow = component({2, 3}, {});
  Key boundary(exact), a(wide), b(narrow), copy(wide);
  assert(boundary.data_size() == 1);
  assert(a.data_size() == 2);
  assert(b.data_size() == 1);
  assert(a.equals(copy));
  // The rolling hash is 3 * first + second for both pairs.
  assert(a.hashkey() == b.hashkey());
  assert(!a.equals(b) && !b.equals(a));

  auto left = component({1, 4}, {1, 6});
  auto right = component({1, 4}, {2, 3});
  Key x(left), y(right);
  assert(x.hashkey() == y.hashkey());
  assert(x.data_size() == y.data_size());
  assert(!x.equals(y) && !y.equals(x));
  assert(!x.equals(boundary));
}

template <typename TProb>
struct Fixture {
  SolverConfiguration config;
  DataAndStatistics<TProb> stats;
  ComponentCache<TProb> cache{config, stats};

  Fixture() {
    config.maximum_cache_size_bytes = 256000000;
    cache.init(8, 0);
    auto root = component({1, 2, 3, 4, 5, 6, 7, 8}, {});
    auto id = cache.createRoot(root);
    assert(id == 1);
  }

  CacheEntryID child(const Component &c, CacheEntryID parent = 1) {
    CacheEntryID pending = 0;
    mpz_class count;
    bool hit = cache.probeCount(c, parent, pending, count);
    assert(!hit && pending != 0);
    return pending;
  }

  bool count(const Component &c, mpz_class &value) {
    CacheEntryID pending = 1;
    bool hit = cache.probeCount(c, 1, pending, value);
    assert(hit == (pending == 0));
    if (!hit)
      cache.invalidateSubtree(pending);
    return hit;
  }
};

static void analyzerStack(bool enabled) {
  SolverConfiguration config;
  config.maximum_cache_size_bytes = 256000000;
  config.perform_component_caching = enabled;
  DataAndStatistics<double> stats;
  LiteralIndexedVector<TriValue> values(6, X_TRI);
  LiteralIndexedVector<Literal> literals(6);
  // Discover {1,2} before {3,4,5}. Sorting swaps their stack positions.
  for (unsigned v : {1, 3, 4}) {
    LiteralID a(v, true), b(v + 1, true);
    literals[a].addBinLinkTo(b);
    literals[b].addBinLinkTo(a);
  }
  vector<LiteralID> pool{SENTINEL_LIT};
  vector<QType> types(6, EXISTENTIAL);
  ComponentAnalyzer<double> analyzer(config, stats, values);
  analyzer.initialize(literals, pool, types);

  StackLevel<double> level(1, 0, 2);
  assert(analyzer.superComponentOf(level).id() == 1);
  assert(stats.num_cached_components_ == 1);
  analyzer.recordRemainingCompsFor(level);
  assert(analyzer.component_stack_size() == 4);
  auto &small = analyzer.currentRemainingComponentOf(level);
  assert(small.num_variables() == 2 && small.id() == (enabled ? 2 : 0));
  level.nextUnprocessedComponent();
  auto &large = analyzer.currentRemainingComponentOf(level);
  assert(large.num_variables() == 3 && large.id() == (enabled ? 3 : 0));

  if (enabled) {
    analyzer.removeAllCachePollutionsOf(level);
    assert(!small.id() && !large.id());
    assert(stats.num_cached_components_ == 1);
    // Repopulate both slots while the invalidated components are still on the stack.
    analyzer.recordRemainingCompsFor(level);
    assert(analyzer.currentRemainingComponentOf(level).id() == 2);
    assert(!small.id() && !large.id());
  }
  unsigned end = analyzer.component_stack_size();
  analyzer.cacheModelCountOf(end - 2, 5);
  analyzer.cacheModelCountOf(end - 1, 3);
  analyzer.cleanRemainingComponentsOf(level);
  assert(analyzer.component_stack_size() == 2);
  assert(stats.num_cached_components_ == (enabled ? 3 : 1));

  analyzer.recordRemainingCompsFor(level);
  assert(stats.num_cache_hits_ == (enabled ? 2 : 0));
  assert(analyzer.component_stack_size() == (enabled ? 2 : 4));
  analyzer.cleanRemainingComponentsOf(level);
}

static void countLifetime() {
  Fixture<double> f;
  auto a = component({1, 6}, {});
  auto b = component({2, 3}, {});  // same hash as a
  auto id = f.child(a);
  mpz_class count = 42;
  assert(!f.count(a, count));  // pending entries are invisible
  f.cache.publishCount(id, 0);
  f.cache.release(id);
  assert(!f.count(b, count));
  assert(f.count(a, count) && count == 0);
  assert(f.stats.num_cache_look_ups_ == 2 && f.stats.num_cache_hits_ == 1);
  assert(f.stats.num_cached_components_ == 2);
}

template <typename TProb>
static void probabilityLifetime() {
  Node trace;
  Fixture<TProb> f;
  auto c = component({4, 5}, {});
  CacheEntryID id = 0, pending = 0;
  TProb value = 1;
  Node *node = &trace;
  assert(!f.cache.probeProb(c, 1, id, value, node));
  assert(id && !node);
  assert(!f.cache.probeProb(c, 1, pending, value, node));
  assert(pending && pending != id && !node);
  f.cache.invalidateSubtree(pending);
  f.cache.publishProb(id, 0, &trace);
  assert(f.cache.probeProb(c, 1, pending, value, node));
  assert(!pending && value == 0 && node == &trace);
  f.cache.invalidateSubtree(id);
  assert(!f.cache.probeProb(c, 1, pending, value, node));
  assert(pending && !node);
  f.cache.publishProb(pending, TProb(0.5), nullptr);
  node = &trace;
  assert(f.cache.probeProb(c, 1, id, value, node));
  assert(!id && value == TProb(0.5) && !node);
}

static void invalidation() {
  Fixture<double> f;
  auto parent = f.child(component({1, 2, 3, 4}, {}));
  auto c = component({1, 2}, {});
  auto child = f.child(c, parent);
  f.cache.publishCount(child, 7);
  f.cache.release(child);
  f.child(component({3, 4}, {}), parent);
  auto s = component({5, 6}, {});
  auto sibling = f.child(s);
  f.cache.publishCount(sibling, 11);
  f.cache.invalidateSubtree(parent);
  assert(f.stats.num_cached_components_ == 2);
  assert(f.child(component({7, 8}, {})) == parent);  // reuse the erased slot
  mpz_class count;
  assert(!f.count(c, count));
  assert(f.count(s, count) && count == 11);
}

static void eviction() {
  Fixture<double> f;
  auto ancestor = f.child(component({1, 2, 3, 4, 5}, {}));
  auto older = f.child(component({1, 2, 3}, {}), ancestor);
  f.cache.publishCount(older, 1);
  auto other = f.child(component({4, 5}, {}));
  f.cache.publishCount(other, 2);
  auto c = component({1, 2}, {});
  auto newer = f.child(c, older);
  f.cache.publishCount(newer, 3);
  for (auto id : {older, other, newer})
    f.cache.release(id);

  // Evict the two oldest entries while retaining the newer descendant.
  f.config.maximum_cache_size_bytes = f.cache.recompute_bytes_memory_usage();
  mpz_class count;
  assert(f.count(c, count) && count == 3);
  f.config.maximum_cache_size_bytes = 256000000;
  assert(!f.count(component({1, 2, 3}, {}), count));
  // The surviving child must now belong to the pinned ancestor.
  f.cache.invalidateSubtree(ancestor);
  assert(!f.count(c, count));
}

int main() {
  consecutiveIds();
  countAcrossWords();
  packedKeys<double>();
  packedKeys<mpq_class>();
  analyzerStack(true);
  analyzerStack(false);
  countLifetime();
  probabilityLifetime<double>();
  probabilityLifetime<mpq_class>();
  invalidation();
  eviction();
}
