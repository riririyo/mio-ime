#pragma once
#include "absl/log/log.h"
#define CHECK(c) if(!(c)) ShimLog{true}<<#c
#define CHECK_EQ(a,b) CHECK((a)==(b))
#define CHECK_NE(a,b) CHECK((a)!=(b))
#define CHECK_GE(a,b) CHECK((a)>=(b))
#define CHECK_GT(a,b) CHECK((a)>(b))
#define CHECK_LE(a,b) CHECK((a)<=(b))
#define CHECK_LT(a,b) CHECK((a)<(b))
#define CHECK_OK(a) CHECK((a).ok())
#define DCHECK(c) CHECK(c)
#define DCHECK_EQ CHECK_EQ
#define DCHECK_NE CHECK_NE
#define DCHECK_GE CHECK_GE
#define DCHECK_GT CHECK_GT
#define DCHECK_LE CHECK_LE
#define DCHECK_LT CHECK_LT
