/*
 * component_types.h
 *
 *  Created on: Aug 23, 2012
 *      Author: Marc Thurley
 */

#ifndef COMPONENT_TYPES_H_
#define COMPONENT_TYPES_H_

#include <assert.h>
#include <vector>

#include "basic_types.h"
#include "structures.h"
#include "containers.h"
using namespace std;

#define NIL_ENTRY 0

typedef unsigned CacheEntryID;
typedef unsigned ComponentDataType;

// State values for variables found during component
// analysis (CA)
typedef unsigned char CA_SearchState;
#define   CA_NIL  0
#define   CA_IN_SUP_COMP  1
#define   CA_SEEN 2
#define   CA_IN_OTHER_COMP  3

#define varsSENTINEL  0
#define clsSENTINEL   NOT_A_CLAUSE

//  the identifier of the components
class Component {
public:

  void reserveSpace(unsigned int num_variables, unsigned int num_clauses) {
    data_.reserve(num_variables + num_clauses + 2);
  }

  void set_id(CacheEntryID id) {
    id_ = id;
  }

  CacheEntryID id() {
    return id_;
  }

  void addVar(const VariableIndex var) {
    // the only time a varsSENTINEL is added should be in a
    // call to closeVariableData(..)
    assert(var != varsSENTINEL);
    data_.push_back(var);
  }

  void closeVariableData() {
    data_.push_back(varsSENTINEL);
    clauses_ofs_ = data_.size();
  }

  void addCl(const ClauseIndex cl) {
    // the only time a clsSENTINEL is added should be in a
    // call to closeClauseData(..)
    assert(cl != clsSENTINEL);
    data_.push_back(cl);
  }

  void closeClauseData() {
    data_.push_back(clsSENTINEL);
  }

  vector<VariableIndex>::const_iterator varsBegin() const {
    return data_.begin();
  }

  vector<ClauseIndex>::const_iterator clsBegin() const {
    return data_.begin() + clauses_ofs_;
  }

  unsigned num_variables() const {
    return clauses_ofs_ - 1;
  }

  unsigned numLongClauses() const {
    return data_.size() - clauses_ofs_ - 1;
  }

  bool empty() const {
    return data_.empty();
  }

  // ssat added v to remove inactive variable FIXME for model count
  // only called by the first component analysis
  void createAsDummyComponent(unsigned max_var_id, unsigned max_clause_id, LiteralIndexedVector<TriValue>& v) {
    data_.clear();
    clauses_ofs_ = 1;
    for (unsigned idvar = 1; idvar <= max_var_id; idvar++){
      if (v[ LiteralID(idvar, false) ]==X_TRI)
        addVar(idvar);
    }
    closeVariableData();
    if (max_clause_id > 0)
      for (unsigned idcl = 1; idcl <= max_clause_id; idcl++){
        //cout << "add cl " << idcl << endl;
        addCl(idcl);
      }
    closeClauseData();
  }

  void print(){
    cout << "Var={";
    unsigned int i=0;
    for(; i<num_variables(); ++i ){
      cout << data_[i];
      if (i!=num_variables()-1) cout << ',';
    }
    cout << "} Cls={";
    i = clauses_ofs_;
    for(;i<data_.size()-1; ++i){
      cout << data_[i];
      if (i!=data_.size()-2) cout << ',';
    }
    cout << "}" << endl;
  }


private:
  // data_ stores the component data:
  // for better cache performance the
  // clause and variable data are stored in
  // a contiguous piece of memory
  // variables SENTINEL clauses SENTINEL
  // this order has to be taken care of on filling
  // in the data!
  vector<unsigned> data_;
  unsigned clauses_ofs_ = 0;
  // id_ will identify denote the entry in the cacheable component database,
  // where a Packed version of this component is stored
  // yet this does not imply that the model count of this component is already known
  // once the model count is known, a link to the packed component will be stored
  // in the hash table
  CacheEntryID id_ = 0;

  // NOTE flag indicating if the component contains only exist var.

};

#endif /* COMPONENT_TYPES_H_ */
