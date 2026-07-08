// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// All rights reserved.
//
// This file is part of the conveyor package. For license information,
// see the LICENSE file in the top level directory of the distribution.


#ifndef BICONVEY_IMPL_H
#define BICONVEY_IMPL_H

#include "biconvey.h"
#include "convey_impl.h"

typedef struct biconveyor_methods {
  int (*push)(biconvey_t* self, const void* query, int64_t to);
  int (*pull)(biconvey_t* self, void* reply);
  int (*advance)(biconvey_t* self, bool done);
  int (*begin)(biconvey_t* self, size_t query_bytes, size_t reply_bytes);
  int (*reset)(biconvey_t* self);
  int (*borrow)(biconvey_t* self, convey_t** borrowed);
  int (*free)(biconvey_t* self);
} biconvey_methods_t;

struct biconveyor {
  const biconvey_methods_t* _class_;
  size_t query_bytes;
  size_t reply_bytes;
  void (*answer)(const void*, void*, void*);
  void* context;
  uint64_t suppress;
};

#endif
