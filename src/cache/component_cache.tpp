/*
 * component_cache.tpp
 *
 *  Created on: Aug 23, 2012
 *      Author: Marc Thurley
 */

#include <algorithm>
#include <sys/sysinfo.h>

template <typename TProb>
void ComponentCache<TProb>::eraseSubtree(CacheEntryID id) {
  CacheEntryID father = entry(id).father();
  if (entry(father).first_descendant() == id) {
    entry(father).set_first_descendant(entry(id).next_sibling());
  } else {
    CacheEntryID act_sibl = entry(father).first_descendant();
    while (act_sibl) {
      CacheEntryID next_sibl = entry(act_sibl).next_sibling();
      if (next_sibl == id) {
        entry(act_sibl).set_next_sibling(entry(next_sibl).next_sibling());
        break;
      }
      act_sibl = next_sibl;
    }
  }
  CacheEntryID next_child = entry(id).first_descendant();
  entry(id).set_first_descendant(0);
  while (next_child) {
    CacheEntryID act_child = next_child;
    next_child = entry(act_child).next_sibling();
    eraseSubtree(act_child);
  }
  removeFromHashTable(id);
  eraseEntry(id);
}

template <typename TProb>
void ComponentCache<TProb>::removeFromHashTable(CacheEntryID id) {
  unsigned int v = clip(entry(id).hashkey());
  if (isBucketAt(v))
    for (auto it = table_[v]->begin(); it != table_[v]->end(); it++) {
      if (*it == id) {
        *it = table_[v]->back();
        table_[v]->pop_back();
        break;
      }
    }
}

template <typename TProb>
void ComponentCache<TProb>::removeFromDescendantsTree(CacheEntryID id) {
  assert(hasEntry(id));
  // we need a father for this all to work
  assert(entry(id).father());
  assert(hasEntry(entry(id).father()));
  // two steps
  // 1. remove id from the siblings list
  CacheEntryID father = entry(id).father();
  if (entry(father).first_descendant() == id) {
    entry(father).set_first_descendant(entry(id).next_sibling());
  } else {
    CacheEntryID act_sibl = entry(father).first_descendant();
    while (act_sibl) {
      CacheEntryID next_sibl = entry(act_sibl).next_sibling();
      if (next_sibl == id) {
        entry(act_sibl).set_next_sibling(entry(next_sibl).next_sibling());
        break;
      }
      act_sibl = next_sibl;
    }
  }

  // 2. add the children of this one as
  //    siblings to the current siblings
  CacheEntryID act_child = entry(id).first_descendant();
  while (act_child) {
    CacheEntryID next_child = entry(act_child).next_sibling();
    entry(act_child).set_father(father);
    entry(act_child).set_next_sibling(entry(father).first_descendant());
    entry(father).set_first_descendant(act_child);
    act_child = next_child;
  }
}

template <typename TProb>
void ComponentCache<TProb>::publishCount(CacheEntryID id, const mpz_class &model_count) {
  CacheBucket &bucket = at(clip(entry(id).hashkey()));
  // when storing the new model count the size of the model count
  // and hence that of the component will change
  statistics_.cache_bytes_memory_usage_ -= entry(id).SizeInBytes();


  entry(id).set_model_count(model_count, my_time_);
  entry(id).set_creation_time(my_time_);
  bucket.push_back(id);
  statistics_.cache_bytes_memory_usage_ += entry(id).SizeInBytes();
}

// FIXME for ssat
template <typename TProb>
void ComponentCache<TProb>::publishProb(CacheEntryID id, const TProb& prob, Node* n) {
  CacheBucket &bucket = at(clip(entry(id).hashkey()));
  // when storing the new model count the size of the model count
  // and hence that of the component will change
  statistics_.cache_bytes_memory_usage_ -= entry(id).SizeInBytes();

  // FIXME for ssat
  entry(id).set_sat_prob(prob);
  entry(id).set_creation_time(my_time_);
  entry(id).setNode(n);
  bucket.push_back(id);
  statistics_.cache_bytes_memory_usage_ += entry(id).SizeInBytes();
}

template <typename TProb>
ComponentCache<TProb>::ComponentCache(SolverConfiguration &conf,
		DataAndStatistics<TProb> &statistics) :
		config_(conf), statistics_(statistics) {
}

template <typename TProb>
void ComponentCache<TProb>::init(unsigned max_variable_id, unsigned max_clause_id) {
	CachedComponent<TProb>::adjustPackSize(max_variable_id, max_clause_id);
	table_.clear();
	entry_base_.clear();
	entry_base_.reserve(2000000);
	entry_base_.push_back(new CachedComponent<TProb>()); // dummy Element
	table_.resize(900001, NULL);
	free_entry_base_slots_.clear();
	free_entry_base_slots_.reserve(10000);

	struct sysinfo info;
	sysinfo(&info);

	min_free_ram_ = info.totalram / 20;
	unsigned long max_cache_bound = 95 * (info.freeram / 100);

	if (config_.maximum_cache_size_bytes == 0) {
		config_.maximum_cache_size_bytes = max_cache_bound;
	}

	if (config_.maximum_cache_size_bytes > info.freeram) {
		cout << endl <<" WARNING: Maximum cache size larger than free RAM available" << endl;
		cout << " Free RAM " << info.freeram / 1000000 << "MB" << endl;
	}

	cout << "Maximum cache size:\t"
			<< config_.maximum_cache_size_bytes / 1000000 << " MB" << endl
			<< endl;

	recompute_bytes_memory_usage();
}

template <typename TProb>
CacheEntryID ComponentCache<TProb>::createEntryFor(const Component &comp,
		unsigned stack_id) {
	my_time_++;
	CacheEntryID id;

	if (statistics_.cache_bytes_memory_usage_
			>= config_.maximum_cache_size_bytes) {
		deleteEntries();
	}

	assert(
			statistics_.cache_bytes_memory_usage_ < config_.maximum_cache_size_bytes);
	if (free_entry_base_slots_.empty()) {
		if (entry_base_.capacity() == entry_base_.size()) {
			entry_base_.reserve(2 * entry_base_.size());
		}
		entry_base_.push_back(new CachedComponent<TProb>(comp));
		id = entry_base_.size() - 1;
	} else {
		id = free_entry_base_slots_.back();
		assert(id < entry_base_.size());
		assert(entry_base_[id] == nullptr);
		free_entry_base_slots_.pop_back();
		entry_base_[id] = new CachedComponent<TProb>(comp);
	}
	entry_base_[id]->setComponentStackID(stack_id);
	entry_base_[id]->set_creation_time(my_time_);

	assert(entry_base_[id]->first_descendant() == 0);
	assert(entry_base_[id]->next_sibling() == 0);
	statistics_.cache_bytes_memory_usage_ += entry_base_[id]->SizeInBytes();
	statistics_.sum_size_cached_components_ += entry_base_[id]->num_variables();
	statistics_.num_cached_components_++;

#ifdef DEBUG
    for (unsigned u = 2; u < entry_base_.size(); u++)
          if (entry_base_[u] != nullptr) {
            assert(entry_base_[u]->father() != id);
            assert(entry_base_[u]->first_descendant() != id);
            assert(entry_base_[u]->next_sibling() != id);
          }
#endif
	return id;
}

template <typename TProb>
void ComponentCache<TProb>::test_descendantstree_consistency() {
	for (unsigned id = 2; id < entry_base_.size(); id++)
		if (entry_base_[id] != nullptr) {
			CacheEntryID act_child = entry(id).first_descendant();
			while (act_child) {
				CacheEntryID next_child = entry(act_child).next_sibling();
				assert(entry(act_child).father() == id);

				act_child = next_child;
			}
			CacheEntryID father = entry(id).father();
			CacheEntryID act_sib = entry(father).first_descendant();
#ifndef NDEBUG
			bool found = false;
#endif
			while (act_sib) {
				CacheEntryID next_sib = entry(act_sib).next_sibling();
#ifndef NDEBUG
				if (act_sib == id)
					found = true;
#endif
				act_sib = next_sib;
			}
			assert(found);
		}
}

template <typename TProb>
unsigned long ComponentCache<TProb>::recompute_bytes_memory_usage() {
	statistics_.cache_bytes_memory_usage_ = sizeof(ComponentCache<TProb>)
			+ sizeof(CacheBucket *) * table_.capacity();
	for (auto pbucket : table_)
		if (pbucket != nullptr)
			statistics_.cache_bytes_memory_usage_ +=
					pbucket->getBytesMemoryUsage();
	for (auto pentry : entry_base_)
		if (pentry != nullptr) {
			statistics_.cache_bytes_memory_usage_ += pentry->SizeInBytes();
		}
	return statistics_.cache_bytes_memory_usage_;
}

template <typename TProb>
bool ComponentCache<TProb>::probeProb(const Component &comp, CacheEntryID parent,
                                      CacheEntryID &pending, TProb &prob, Node *&node) {
  node = nullptr;
  assert(hasEntry(parent));
  // Only the nonzero pin matters. Component sorting can change stack positions.
  pending = createEntryFor(comp, 1);
  auto &packedcomp = entry(pending);
  unsigned v = clip(packedcomp.hashkey());
  if (isBucketAt(v)) {
    statistics_.num_cache_look_ups_++;
    for (auto it = table_[v]->begin(); it != table_[v]->end(); ++it) {
      auto &stored = entry(*it);
      if (packedcomp.hashkey() == stored.hashkey() && stored.equals(packedcomp)) {
        statistics_.num_cache_hits_++;
        statistics_.sum_cache_hit_sizes_ += stored.num_variables();
        prob = stored.sat_prob();
        node = stored.get_node();
        eraseEntry(pending);
        pending = 0;
        return true;
      }
    }
  }
  packedcomp.set_father(parent);
  add_descendant(parent, pending);
  return false;
}

template <typename TProb>
bool ComponentCache<TProb>::probeCount(const Component &comp, CacheEntryID parent,
                                       CacheEntryID &pending, mpz_class &count) {
  assert(hasEntry(parent));
  // Only the nonzero pin matters. Component sorting can change stack positions.
  pending = createEntryFor(comp, 1);
  auto &packedcomp = entry(pending);
  unsigned v = clip(packedcomp.hashkey());
  if (isBucketAt(v)) {
    statistics_.num_cache_look_ups_++;
    for (auto it = table_[v]->begin(); it != table_[v]->end(); ++it) {
      auto &stored = entry(*it);
      if (packedcomp.hashkey() == stored.hashkey() && stored.equals(packedcomp)) {
        statistics_.num_cache_hits_++;
        statistics_.sum_cache_hit_sizes_ += stored.num_variables();
        count = stored.model_count();
        eraseEntry(pending);
        pending = 0;
        return true;
      }
    }
  }
  packedcomp.set_father(parent);
  add_descendant(parent, pending);
  return false;
}

template <typename TProb>
bool ComponentCache<TProb>::deleteEntries() {
	assert(
			statistics_.cache_bytes_memory_usage_ >= config_.maximum_cache_size_bytes);

	vector<double> scores;
	for (auto it = entry_base_.begin() + 1; it != entry_base_.end(); it++)
		if (*it != nullptr && (*it)->deletable()) {
			scores.push_back((double) (*it)->creation_time());
		}
	sort(scores.begin(), scores.end());
	double cutoff = scores[scores.size() / 2];

	//cout << "cutoff" << cutoff  << " entries: "<< entry_base_.size()<< endl;

	// first : go through the EntryBase and mark the entries to be deleted as deleted (i.e. EMPTY
	// note we start at index 2,
	// since index 1 is the whole formula,
	// should always stay here!
	for (unsigned id = 2; id < entry_base_.size(); id++)
		if (entry_base_[id] != nullptr && entry_base_[id]->deletable()) {
			double as = (double) entry_base_[id]->creation_time();
			if (as <= cutoff) {
				removeFromDescendantsTree(id);
				eraseEntry(id);
			}
		}
	// then go through the Hash Table and erase all Links to empty entries
	for (auto pbucket : table_)
		if (pbucket != nullptr) {
			for (auto bt = pbucket->rbegin(); bt != pbucket->rend(); bt++) {
				if (entry_base_[*bt] == nullptr) {
					*bt = pbucket->back();
					pbucket->pop_back();
				}
			}
		}
#ifdef DEBUG
	test_descendantstree_consistency();
#endif

	statistics_.sum_size_cached_components_ = 0;
	for (unsigned id = 2; id < entry_base_.size(); id++)
		if (entry_base_[id] != nullptr) {
			statistics_.sum_size_cached_components_ +=
					entry_base_[id]->num_variables();
		}

	statistics_.num_cached_components_ = entry_base_.size();
	statistics_.cache_bytes_memory_usage_ = recompute_bytes_memory_usage();

	//cout << " \t entries: "<< entry_base_.size() - free_entry_base_slots_.size()<< endl;
	return true;
}
