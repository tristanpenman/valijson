#include <cstdlib>
#include <new>
#include <string>

#include <gtest/gtest.h>

#include <valijson/adapters/std_string_adapter.hpp>
#include <valijson/constraints/concrete_constraints.hpp>
#include <valijson/schema.hpp>

namespace {

bool g_fail_alloc = false;

void *testAlloc(std::size_t size)
{
    if (g_fail_alloc) {
        return nullptr;
    }

    return std::malloc(size == 0 ? 1 : size);
}

void testFree(void *ptr)
{
    std::free(ptr);
}

class FailAllocGuard
{
public:
    explicit FailAllocGuard(bool enable)
      : m_previous(g_fail_alloc) {
        g_fail_alloc = enable;
    }

    ~FailAllocGuard() {
        g_fail_alloc = m_previous;
    }

private:
    bool m_previous;
};

TEST(ExceptionSafetyTest, ConstConstraintCopiesEmptyValue)
{
    valijson::constraints::ConstConstraint empty;
    valijson::constraints::ConstConstraint copy(empty);
    EXPECT_EQ(nullptr, copy.getValue());

    valijson::Schema schema;
    const valijson::Subschema *subschema = schema.createSubschema();
    schema.addConstraintToSubschema(empty, subschema);
}

#if VALIJSON_USE_EXCEPTIONS
TEST(ExceptionSafetyTest, CustomAllocatorThrowsOnAllocationFailure)
{
    FailAllocGuard fail(true);

    valijson::constraints::PatternConstraint constraint(&testAlloc, &testFree);
    EXPECT_THROW(constraint.setPattern(std::string(64, 'a')), std::bad_alloc);
}

TEST(ExceptionSafetyTest, CustomAllocatorThrowsOnContainerAllocationFailure)
{
    valijson::Schema schema;
    const valijson::Subschema *subschema = schema.createSubschema();

    FailAllocGuard fail(true);

    valijson::constraints::AnyOfConstraint constraint(&testAlloc, &testFree);
    EXPECT_THROW(constraint.addSubschema(subschema), std::bad_alloc);
}
#endif

} // namespace
