// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Declares data movement functions for in-place sorting.


// Exchange the contents of the nonoverlapping n-long arrays p[] and q[]
// of s-byte items.  The items do not have to be kept in their original
// order.  The pointers p and q must be aligned to the largest power of
// two that divides (s | 8).

void usort_swap_memory(char* p, char* q, int64_t n, size_t s);


// Cyclically permute the contents of the nonoverlapping n-long arrays
// of s-byte items pointed to by cycle[0], ..., cycle[k-1]: move
// cycle[0][0:n-1] into cycle[1][0:n-1], and so on.  The items do not
// have to be kept in their original order.  Each pointer cycle[i] must
// be aligned to the largest power of two that divides (s | 8).

void usort_cycle_memory(char* cycle[], int64_t k, int64_t n, size_t s);
