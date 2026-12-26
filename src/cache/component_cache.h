/*
 * component_cache.h
 *
 *  Created on: Aug 23, 2012
 *      Author: Marc Thurley
 */

#ifndef COMPONENT_CACHE_H_
#define COMPONENT_CACHE_H_

#include "entry.h"

class CacheBucket: protected vector<CacheEntryID> {
  template <typename TProb>
  friend class ComponentCache;

public:
  unsigned long getBytesMemoryUsage() {
    return sizeof(CacheBucket) + this->size() * sizeof(CacheEntryID);
  }
};

template <typename TProb>
class ComponentCache {
public:

  void init(unsigned max_variable_id, unsigned max_clause_id);

  CacheEntryID createRoot(const Component &root) {
    assert(entry_base_.size() == 1);
    CacheEntryID id = createEntryFor(root, 1);
    assert(id == 1 && !entry(id).deletable());
    return id;
  }

  void release(CacheEntryID id) {
    if (id)
      entry(id).eraseComponentStackID();
  }

  // compute the size in bytes of the component cache from scratch
  // the value is stored in bytes_memory_usage_
  unsigned long recompute_bytes_memory_usage();

  void add_descendant(CacheEntryID compid, CacheEntryID descendantid) {
    assert(descendantid != entry(compid).first_descendant());
    entry(descendantid).set_next_sibling(entry(compid).first_descendant());
    entry(compid).set_first_descendant(descendantid);
  }
  void remove_firstdescendantOf(CacheEntryID compid) {
    CacheEntryID desc = entry(compid).first_descendant();
    if (desc != 0)
      entry(compid).set_first_descendant(entry(desc).next_sibling());
  }
  unsigned long used_memory_MB() {
    return recompute_bytes_memory_usage() / 1000000;
  }

  ComponentCache(SolverConfiguration &conf, DataAndStatistics<TProb> &statistics);

  ~ComponentCache() {
    for (auto &pbucket : table_)
      if (pbucket != nullptr)
        delete pbucket;
    for (auto &pentry : entry_base_)
      if (pentry != nullptr)
        delete pentry;
  }

  CachedComponent<TProb> &entry(CacheEntryID id) {
    assert(entry_base_.size() > id);
    assert(entry_base_[id] != nullptr);
    return *entry_base_[id];
  }

  bool hasEntry(CacheEntryID id) {
    assert(entry_base_.size() > id);
    return entry_base_[id];
  }

  // removes the entry id from the hash table
  // but not from the entry base
  inline void removeFromHashTable(CacheEntryID id);

  void invalidateSubtree(CacheEntryID id) {
    if (!id)
      return;
    assert(id != 1);
    eraseSubtree(id);
#ifdef DEBUG
    test_descendantstree_consistency();
#endif
  }

  // creates a CCacheEntry in the entry base
  // which contains a packed copy of comp
  // returns the id of the entry created
  // stores in the entry the position of
  // comp which is a part of the component stack
  CacheEntryID createEntryFor(const Component &comp, unsigned stack_id);

  // unchecked erase of an entry from entry_base_
  void eraseEntry(CacheEntryID id) {
    statistics_.cache_bytes_memory_usage_ -= entry_base_[id]->SizeInBytes();
    statistics_.sum_size_cached_components_ -= entry_base_[id]->num_variables();
    statistics_.num_cached_components_--;
    delete entry_base_[id];
    entry_base_[id] = nullptr;
    free_entry_base_slots_.push_back(id);
  }


  // store the number in model_count as the model count of CacheEntryID id
  inline void publishCount(CacheEntryID id, const mpz_class &model_count);
  inline void publishProb(CacheEntryID id, const TProb& prob, Node* n);

  // A miss returns a pinned child. A hit copies the result and clears pending.
  bool probeCount(const Component &comp, CacheEntryID parent,
                  CacheEntryID &pending, mpz_class &count);
  bool probeProb(const Component &comp, CacheEntryID parent,
                 CacheEntryID &pending, TProb &prob, Node *&node);

  bool deleteEntries();

  // delete entries, keeping the descendants tree consistent
  inline void removeFromDescendantsTree(CacheEntryID id);

private:
  inline void eraseSubtree(CacheEntryID id);
  inline void test_descendantstree_consistency();

  unsigned int clip(long unsigned int ofs) {
    return ofs % table_.size();
  }

  CacheBucket &at(unsigned int ofs) {
    if (table_[ofs] == NULL) {
      num_occupied_buckets_++;
      table_[ofs] = new CacheBucket();
    }
    return *table_[ofs];
  }

  bool isBucketAt(unsigned int ofs) {
    return table_[ofs] != NULL;
  }

  vector<CachedComponent<TProb>*> entry_base_;
  vector<CacheEntryID> free_entry_base_slots_;

  // the actual hash table
  // by means of which the cache is accessed
  vector<CacheBucket *> table_;

  SolverConfiguration &config_;
  DataAndStatistics<TProb> &statistics_;

  // unsigned long num_buckets_ = 0;
  unsigned long num_occupied_buckets_ = 0;
  unsigned long my_time_ = 0;

  // minimum amount of RAM the solver leaves free
  // so as to avoid that the system starts paging
  // currently set to 5% of total RAM size
  unsigned long min_free_ram_ = 0;
};

#include "component_cache.tpp"

#endif /* COMPONENT_CACHE_H_ */
