/*
 * entry.h
 *
 *  Created on: Aug 23, 2012
 *      Author: Marc Thurley
 */

#ifndef ENTRY_H_
#define ENTRY_H_

#include "keys/packed_ids.h"

// CachedComponent Adds Structure to PackedComponent that is
// necessary to store it in the cache
// namely, the descendant tree structure that
// allows for the removal of cache pollutions
template <typename TProb>
class CachedComponent: public PackedComponent<TProb> {

  // the position where this
  // component is stored in the component stack
  // if this is non-zero, we may not simply delete this
  // component
  unsigned component_stack_id_ = 0;

  // theFather and theDescendants:
  // each CCacheEntry is a Node in a tree which represents the relationship
  // of the components stored
  CacheEntryID father_ = 0;
  CacheEntryID first_descendant_ = 0;
  CacheEntryID next_sibling_ = 0;

public:
  // a cache entry is deletable
  // only if it is not connected to an active
  // component in the component stack
  bool deletable() {
    return component_stack_id_ == 0;
  }
  void eraseComponentStackID() {
    component_stack_id_ = 0;
  }
  void setComponentStackID(unsigned id) {
    component_stack_id_ = id;
  }
  unsigned component_stack_id() {
    return component_stack_id_;
  }

  void setNode(Node* n){
    this->set_node(n);
  }

  void clear() {
    // before deleting the contents of this component,
    // we should make sure that this component is not present in the component stack anymore!
    assert(component_stack_id_ == 0);
    if (this->data_)
      delete this->data_;
    this->data_ = nullptr;
  }

  CachedComponent() {
  }

  // CachedComponent(Component &comp, const mpz_class &model_count,
  //     unsigned long time) :
  //     PackedComponent(comp, model_count, time) {
  // }

  CachedComponent(const Component& comp) :
      PackedComponent<TProb>(comp) {
  }
  unsigned long SizeInBytes() const {
    return sizeof(CachedComponent)
        + PackedComponent<TProb>::data_size() * sizeof(unsigned)
        // and add the memory usage of model_count_
        // which is:
        + sizeof(mpz_class)
        + this->model_count().get_mpz_t()->_mp_size * sizeof(mp_limb_t);
  }

  // BEGIN Cache Pollution Management

  void set_father(CacheEntryID f) {
    father_ = f;
  }
  CacheEntryID father() const {
    return father_;
  }

  void set_next_sibling(CacheEntryID sibling) {
    next_sibling_ = sibling;
  }
  CacheEntryID next_sibling() {
    return next_sibling_;
  }

  void set_first_descendant(CacheEntryID descendant) {
    first_descendant_ = descendant;
  }
  CacheEntryID first_descendant() {
    return first_descendant_;
  }
};

#endif /* ENTRY_H_ */
