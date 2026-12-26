#include "component_types.h"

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

int main() {
  consecutiveIds();
  countAcrossWords();
  packedKeys<double>();
  packedKeys<mpq_class>();
}
