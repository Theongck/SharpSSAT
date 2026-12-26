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
}

int main() {
  consecutiveIds();
}
