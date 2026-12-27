#include "automatia_detached_world.hpp"

namespace AutomatiaDetachedWorld
{
namespace
{
thread_local EntityRegistrationContext* activeRegistrationContext = nullptr;
}

ScopedEntityRegistrationContext::ScopedEntityRegistrationContext(
    EntityRegistrationContext& context)
    : previous(activeRegistrationContext)
{
    activeRegistrationContext = &context;
}

ScopedEntityRegistrationContext::~ScopedEntityRegistrationContext()
{
    activeRegistrationContext = previous;
}

EntityRegistrationContext* registrationContextFor(list_t* entityList)
{
    return activeRegistrationContext
        && activeRegistrationContext->entityList == entityList
        ? activeRegistrationContext
        : nullptr;
}
}
