
#ifndef EZ_CUTIL_EZ_TEST_H
#define EZ_CUTIL_EZ_TEST_H

#include "ez_list.h"

#define TCONCAT3(a, b, c) TCONCAT3I(a, b, c)
#define TCONCAT3I(a, b, c) a##b##c

#define CHAR_TEXT3(a, b, c) #a b #c

#define STR2(a) STR1(a)
#define STR1(a) #a

typedef int TEST_RESULT;

#define R_CONTINUE 0
#define R_FAIL_BREAK 1

typedef struct test_s test_t;

typedef void (*TEST_FUNC)(test_t*);

struct test_s {
    const char* name;
    TEST_FUNC func;
    list_head_t next;
    char* msg;
    TEST_RESULT result;
};

void init_default_suite();

void suite_add_test(test_t* test);

void run_default_suite();

#define TEST(B, N)                                                                            \
    static void TCONCAT3(B, N, _test)(test_t * __test_result);                                \
    static struct test_s TCONCAT3(B, N, _test_def) = {                                        \
        .name = CHAR_TEXT3(B, ".", N), .func = &TCONCAT3(B, N, _test), .result = R_CONTINUE}; \
    static void TCONCAT3(B, N, _test)(test_t * __test_result)

#define SUITE_ADD_TEST(base, name) suite_add_test(&TCONCAT3(base, name, _test_def))

//////////////////////////////////////////////////////////////////////////////////////
// 通用测试表达示
#define ASSERT_EQ(var1, var2) _ASSERT_PRED_(_CmpEQ, var1, var2, R_FAIL_BREAK)
#define ASSERT_NE(var1, var2) _ASSERT_PRED_(_CmpNE, var1, var2, R_FAIL_BREAK)
#define ASSERT_GT(var1, var2) _ASSERT_PRED_(_CmpGT, var1, var2, R_FAIL_BREAK)
#define ASSERT_GE(var1, var2) _ASSERT_PRED_(_CmpGE, var1, var2, R_FAIL_BREAK)
#define ASSERT_LE(var1, var2) _ASSERT_PRED_(_CmpLE, var1, var2, R_FAIL_BREAK)
#define ASSERT_LT(var1, var2) _ASSERT_PRED_(_CmpLT, var1, var2, R_FAIL_BREAK)

//////////////////////////////////////////////////////////////////////////////////////
// 封装 Pred
#define _ASSERT_PRED_(pred_func, v1, v2, on_failure) pred_func(v1, v2, on_failure)

#define _ASSERT_FILE_LINE_3(a, b, c, d) __FILE__ ":" STR2(__LINE__) d #a b #c

// 具体 Pred
//
#define _CmpEQ(lv, rv, tr)                                                   \
    if (!((lv) == (rv))) {                                                   \
        __test_result->msg = _ASSERT_FILE_LINE_3(lv, "==", rv, " failed: "); \
        __test_result->result = tr;                                          \
    }

#define _CmpGT(lv, rv, tr)                                                     \
    if (!((lv) > (rv))) {                                                      \
        __test_result->msg = _ASSERT_FILE_LINE_3(lv, ">", rv, " failed: ");    \
        __test_result->result = tr;                                            \
    }

#define _CmpGE(lv, rv, tr)                                                     \
    if (!((lv) >= (rv))) {                                                     \
        __test_result->msg = _ASSERT_FILE_LINE_3(lv, ">=", rv, " failed: ");   \
        __test_result->result = tr;                                             \
    }

#define _CmpLE(lv, rv, tr)                                                     \
    if (!((lv) <= (rv))) {                                                     \
        __test_result->msg = _ASSERT_FILE_LINE_3(lv, "<=", rv, " failed: ");   \
        __test_result->result = tr;                                             \
    }

#define _CmpLT(lv, rv, tr)                                                     \
    if (!((lv) < (rv))) {                                                      \
        __test_result->msg = _ASSERT_FILE_LINE_3(lv, "<", rv, " failed: ");    \
        __test_result->result = tr;                                            \
    }

#define _CmpNE(lv, rv, tr)                                                     \
    if (!((lv) != (rv))) {                                                     \
        __test_result->msg = _ASSERT_FILE_LINE_3(lv, "!=", rv, " failed: ");  \
        __test_result->result = tr;                                            \
    }
#endif  // EZ_CUTIL_EZ_TEST_H
