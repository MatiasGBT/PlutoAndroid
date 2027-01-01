/* C++ imports that are the ones of the NDK, with another name.
 *
 * Only what the Itanium ABI or the stable ABI of libc++ fixes goes here, which is why it
 * is the same in the library of the game and in that of the NDK: exceptions, RTTI, guards
 * and exception classes. The rest is in src/cxx_*.cpp.
 *
 * The _ZTI and _ZTV have to be these very objects and not copies: catch and
 * dynamic_cast compare addresses, and the runtime throws these types too.
 */
hle___cxa_allocate_exception = __cxa_allocate_exception;
hle___cxa_free_exception = __cxa_free_exception;
/* The destructors that main passes to __cxa_throw are always imports: they come in through
 * their trampoline, which restores x18. */
hle___cxa_throw = __cxa_throw;
hle___cxa_rethrow = __cxa_rethrow;
hle___cxa_begin_catch = __cxa_begin_catch;
hle___cxa_end_catch = __cxa_end_catch;
hle___cxa_get_exception_ptr = __cxa_get_exception_ptr;
hle___cxa_guard_acquire = __cxa_guard_acquire;
hle___cxa_guard_release = __cxa_guard_release;
hle___cxa_guard_abort = __cxa_guard_abort;
hle___dynamic_cast = __dynamic_cast;
hle___gxx_personality_v0 = __gxx_personality_v0;
hle__Unwind_Resume = _Unwind_Resume;

hle__ZTVN10__cxxabiv116__enum_type_infoE = _ZTVN10__cxxabiv116__enum_type_infoE;
hle__ZTVN10__cxxabiv117__class_type_infoE = _ZTVN10__cxxabiv117__class_type_infoE;
hle__ZTVN10__cxxabiv119__pointer_type_infoE = _ZTVN10__cxxabiv119__pointer_type_infoE;
hle__ZTVN10__cxxabiv120__function_type_infoE = _ZTVN10__cxxabiv120__function_type_infoE;
hle__ZTVN10__cxxabiv120__si_class_type_infoE = _ZTVN10__cxxabiv120__si_class_type_infoE;
hle__ZTVN10__cxxabiv121__vmi_class_type_infoE = _ZTVN10__cxxabiv121__vmi_class_type_infoE;
hle__ZTIv = _ZTIv;
hle__ZTIDn = _ZTIDn;
hle__ZTIb = _ZTIb;
hle__ZTIi = _ZTIi;
hle__ZTIl = _ZTIl;
hle__ZTIf = _ZTIf;
hle__ZTId = _ZTId;
hle__ZTIPKc = _ZTIPKc;

hle__ZTISt9exception = _ZTISt9exception;
hle__ZTVSt9exception = _ZTVSt9exception;
hle__ZNSt9exceptionD1Ev = _ZNSt9exceptionD1Ev;
hle__ZNKSt9exception4whatEv = _ZNKSt9exception4whatEv;
hle__ZNSt11logic_errorC2EPKc = _ZNSt11logic_errorC2EPKc;
hle__ZTISt12length_error = _ZTISt12length_error;
hle__ZTVSt12length_error = _ZTVSt12length_error;
hle__ZNSt12length_errorD1Ev = _ZNSt12length_errorD1Ev;
hle__ZTISt13runtime_error = _ZTISt13runtime_error;
hle__ZNSt13runtime_errorD2Ev = _ZNSt13runtime_errorD2Ev;
hle__ZNKSt13runtime_error4whatEv = _ZNKSt13runtime_error4whatEv;
hle__ZTINSt3__111regex_errorE = _ZTINSt6__ndk111regex_errorE;
hle__ZNSt3__111regex_errorC1ENS_15regex_constants10error_typeE = _ZNSt6__ndk111regex_errorC1ENS_15regex_constants10error_typeE;
hle__ZNSt3__111regex_errorD1Ev = _ZNSt6__ndk111regex_errorD1Ev;
hle__ZTINSt3__119__shared_weak_countE = _ZTINSt6__ndk119__shared_weak_countE;
hle__ZNSt3__112__next_primeEm = _ZNSt6__ndk112__next_primeEm;
/* struct __state is the same in both, and __exec allocates no memory. */
hle__ZNKSt3__123__match_any_but_newlineIcE6__execERNS_7__stateIcEE = _ZNKSt6__ndk123__match_any_but_newlineIcE6__execERNS_7__stateIcEE;
