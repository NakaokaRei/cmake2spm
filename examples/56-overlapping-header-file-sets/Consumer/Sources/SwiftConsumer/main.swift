import MembershipSDK

precondition(membership_value() == 42)
#if CHECK_PRIVATE_API
precondition(MEMBERSHIP_PRIVATE_VALUE == 42)
#endif
