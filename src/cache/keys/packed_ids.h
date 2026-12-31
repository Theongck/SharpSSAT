/*
 * packed_ids.h
 *
 *  Created on: Aug 23, 2012
 *      Author: Marc Thurley
 */

#ifndef PACKED_IDS_H_
#define PACKED_IDS_H_

#include <bit>
#include <math.h>
#include "../../component_types.h"
#include "../../strategy.h"

template <class T>
 class BitStuffer {
 public:
  BitStuffer(T* data):data_start_(data),p(data){
    *p = 0;
  }

  void stuff(const unsigned val, const unsigned num_bits_val){
      assert(num_bits_val > 0);
      assert((val >> num_bits_val) == 0);
      if(end_of_bits_ == 0)
        *p = 0;
      assert((*p >> end_of_bits_) == 0);
      *p |= val << end_of_bits_;
      end_of_bits_ += num_bits_val;
      if (end_of_bits_ > _bits_per_block){
        //assert(*p);
        end_of_bits_ -= _bits_per_block;
        *(++p) = val >> (num_bits_val - end_of_bits_);
        assert(!(end_of_bits_ == 0) | (*p == 0));
      }
      else if (end_of_bits_ == _bits_per_block){
        end_of_bits_ -= _bits_per_block;
        p++;
      }
  }

  void assert_size(unsigned size){
    if(end_of_bits_ == 0)
       p--;
    assert(p - data_start_ == size - 1);
  }

 private:
  T* data_start_ = nullptr;
  T* p = nullptr;
  // in the current block
  // the bit postion just after the last bit written
  unsigned end_of_bits_ = 0;

  static const unsigned _bits_per_block = (sizeof(T) << 3);

};

// Packed Component Base Class

template <typename TProb>
class BasePackedComponent {
public:
  static unsigned bits_per_variable() {
    return _bits_per_variable;
  }
  static unsigned variable_mask() {
      return _variable_mask;
  }
  static unsigned bits_per_clause() {
    return _bits_per_clause;
  }

  static unsigned bits_per_block(){
	  return _bits_per_block;
  }

  static unsigned bits_of_data_size(){
    return _bits_of_data_size;
  }

  static void adjustPackSize(unsigned int maxVarId, unsigned int maxClId);

  BasePackedComponent() {}
  BasePackedComponent(unsigned creation_time): creation_time_(creation_time) {}

  ~BasePackedComponent() {
    if (data_)
      delete[] data_;
  }
  static void outbit(unsigned v){
   for(auto i=0; i<32;i++){
      cout << ((v&2147483648)?"1":"0");
      v&=2147483648-1;
      v <<= 1;
    }
  }

  static unsigned log2(unsigned v){
         // taken from
         // http://graphics.stanford.edu/~seander/bithacks.html#IntegerLogLookup
         static const char LogTable256[256] =
         {
         #define LT(n) n, n, n, n, n, n, n, n, n, n, n, n, n, n, n, n
             -1, 0, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3,
             LT(4), LT(5), LT(5), LT(6), LT(6), LT(6), LT(6),
             LT(7), LT(7), LT(7), LT(7), LT(7), LT(7), LT(7), LT(7)
         };

         unsigned r;     // r will be lg(v)
         unsigned int t, tt; // temporaries

         if ((tt = (v >> 16)))
         {
           r = (t = (tt >> 8)) ? 24 + LogTable256[t] : 16 + LogTable256[tt];
         }
         else
         {
           r = (t = (v >> 8)) ? 8 + LogTable256[t] : LogTable256[v];
         }
         return r;
  }

  unsigned creation_time() {
    return creation_time_;
  }

  const mpz_class& model_count() const {
    return model_count_;
  }

  const TProb& sat_prob() const{
    return sat_prob_;
  }

  void set_node(Node* n){
    node_ = n;
  }

  Node* get_node(){
    return node_;
  }

  unsigned alloc_of_model_count() const{
        return sizeof(mpz_class)
               + model_count_.get_mpz_t()->_mp_alloc * sizeof(mp_limb_t);
  }

  void set_creation_time(unsigned time) {
    creation_time_ = time;
  }

  void set_model_count(const mpz_class& rn, unsigned time) {
    model_count_ = rn;
    length_solution_period_and_flags_ = (time - creation_time_) | (length_solution_period_and_flags_ & 1);
  }

  void set_sat_prob(const TProb& prob, unsigned time){
    sat_prob_ = prob;
    length_solution_period_and_flags_ = (time - creation_time_) | (length_solution_period_and_flags_ & 1);
  }

  void set_sat_prob(const TProb& prob){
    sat_prob_ = prob;
    //length_solution_period_and_flags_ = (time - creation_time_) | (length_solution_period_and_flags_ & 1);
  }

  unsigned hashkey() const  {
    return hashkey_;
  }

  bool modelCountFound(){
    return (length_solution_period_and_flags_ >> 1);
  }

 // inline bool equals(const BasePackedComponent &comp) const;

  // a cache entry is deletable
  // only if it is not connected to an active
  // component in the component stack
  bool isDeletable() const {
    return length_solution_period_and_flags_ & 1;
  }
  void set_deletable() {
    length_solution_period_and_flags_ |= 1;
  }

  void clear() {
    // before deleting the contents of this component,
    // we should make sure that this component is not present in the component stack anymore!
    assert(isDeletable());
    if (data_)
      delete data_;
    data_ = nullptr;
  }

  static unsigned _debug_static_val;

protected:
  // data_ contains in packed form the variable indices
  // and clause indices of the component ordered
  // structure is
  // var var ... clause clause ...
  // clauses begin at clauses_ofs_
  unsigned* data_ = nullptr;

  unsigned hashkey_ = 0;

  mpz_class model_count_;
  TProb sat_prob_;
  Node*     node_;


  unsigned creation_time_ = 1;


  // this is:  length_solution_period = length_solution_period_and_flags_ >> 1
  // length_solution_period == 0 means unsolved
  // and the first bit is "delete_permitted"
  unsigned length_solution_period_and_flags_ = 0;

  // deletion is permitted only after
  // the copy of this component in the stack
  // does not exist anymore


protected:
  static unsigned _bits_per_clause, _bits_per_variable; // bitsperentry
  static unsigned _bits_of_data_size; // number of bits needed to store the data size
  static unsigned _data_size_mask;
  static unsigned _variable_mask, _clause_mask;
  static const unsigned _bits_per_block= (sizeof(unsigned) << 3);

};


template <typename TProb>
class DifferencePackedComponent:public BasePackedComponent<TProb> {
public:

  DifferencePackedComponent() {
  }

  DifferencePackedComponent(const Component& rComp) {

    unsigned max_var_diff = 0;
    unsigned hashkey_vars = *rComp.varsBegin();
    for (auto it = rComp.varsBegin() + 1; *it != varsSENTINEL; it++) {
      hashkey_vars = (hashkey_vars * 3) + *it;
      if ((*it - *(it - 1)) - 1 > max_var_diff)
        max_var_diff = (*it - *(it - 1)) - 1 ;
    }

    unsigned hashkey_clauses = *rComp.clsBegin();
    unsigned max_clause_diff = 0;
    if (*rComp.clsBegin()) {
      for (auto jt = rComp.clsBegin() + 1; *jt != clsSENTINEL; jt++) {
        hashkey_clauses = hashkey_clauses*3 + *jt;
        if (*jt - *(jt - 1) - 1 > max_clause_diff)
          max_clause_diff = *jt - *(jt - 1) - 1;
      }
    }

    this->hashkey_ = hashkey_vars + ((unsigned) hashkey_clauses << 11) + ((unsigned) hashkey_clauses >> 23);

    //VERIFIED the definition of bits_per_var_diff and bits_per_clause_diff
    unsigned bits_per_var_diff = std::bit_width(max_var_diff);
    unsigned bits_per_clause_diff = std::bit_width(max_clause_diff);

    assert(bits_per_var_diff <= 31);
    assert(bits_per_clause_diff <= 31);

    unsigned data_size_vars = this->bits_of_data_size() + 2*this->bits_per_variable() + 5;

    data_size_vars += (rComp.num_variables() - 1) * bits_per_var_diff ;

    unsigned data_size_clauses = 0;
    if(*rComp.clsBegin())
      data_size_clauses += this->bits_per_clause() + 5
        + (rComp.numLongClauses() - 1) * bits_per_clause_diff;

    unsigned data_size = (data_size_vars + data_size_clauses)/this->bits_per_block();
      data_size+=  ((data_size_vars + data_size_clauses) % this->bits_per_block())? 1 : 0;

    this->data_ = new unsigned[data_size];

    assert((data_size >> this->bits_of_data_size()) == 0);
    BitStuffer<unsigned> bs(this->data_);

    bs.stuff(data_size, this->bits_of_data_size());
    bs.stuff(rComp.num_variables(), this->bits_per_variable());
    bs.stuff(bits_per_var_diff, 5);
    bs.stuff(*rComp.varsBegin(), this->bits_per_variable());

    if(bits_per_var_diff)
    for (auto it = rComp.varsBegin() + 1; *it != varsSENTINEL; it++)
      bs.stuff(*it - *(it - 1) - 1, bits_per_var_diff);


    if (*rComp.clsBegin()) {
      bs.stuff(bits_per_clause_diff, 5);
      bs.stuff(*rComp.clsBegin(), this->bits_per_clause());
      if(bits_per_clause_diff)
      for (auto jt = rComp.clsBegin() + 1; *jt != clsSENTINEL; jt++)
        bs.stuff(*jt - *(jt - 1) - 1, bits_per_clause_diff);
    }

    // to check wheter the "END" block of bits_per_clause()
    // many zeros fits into the current
    //bs.end_check(bits_per_clause());
    // this will tell us if we computed the data_size
    // correctly
    bs.assert_size(data_size);
  }

  unsigned num_variables() const {
    const unsigned offset = this->bits_of_data_size();
    uint64_t header = this->data_[0];
    if (offset + this->bits_per_variable() > this->bits_per_block())
      header |= uint64_t(this->data_[1]) << this->bits_per_block();
    return (header >> offset) & this->variable_mask();
  }

  unsigned data_size() const {
    if (!this->data_) return 0;
    return *this->data_ & this->_data_size_mask;
  }

  unsigned data_only_byte_size() const {
    return data_size()* sizeof(unsigned);
  }

  unsigned raw_data_byte_size() const {
    return data_size()* sizeof(unsigned)
      + this->model_count_.get_mpz_t()->_mp_alloc * sizeof(mp_limb_t);
  }

    // raw data size with the overhead
    // for the supposed 16byte alignment of malloc
//     unsigned sys_overhead_raw_data_byte_size() const {
//       unsigned ds = data_size()* sizeof(unsigned);
//       unsigned ms = model_count_.get_mpz_t()->_mp_alloc * sizeof(mp_limb_t);
// //      unsigned mask = 0xfffffff8;
// //      return (ds & mask) + ((ds & 7)?8:0)
// //            +(ms & mask) + ((ms & 7)?8:0);
//       unsigned mask = 0xfffffff0;
//             return (ds & mask) + ((ds & 15)?16:0)
//                   +(ms & mask) + ((ms & 15)?16:0);
//     }

  bool equals(const DifferencePackedComponent& comp) const {
    if(this->hashkey_ != comp.hashkey())
      return false;
    unsigned* p = this->data_;
    unsigned* r = comp.data_;
    while(p != this->data_ + data_size()) {
        if(*(p++) != *(r++))
            return false;
    }
    return true;
  }

private:

};

template <typename TProb>
using PackedComponent = DifferencePackedComponent<TProb>;

#endif /* PACKED_IDS_H_ */
