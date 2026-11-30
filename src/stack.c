/* Pull libnix's startup stack-switch hook out of its static archive.
 * Defining the size alone does not cause the linker to include the hook. */
extern void __stkinit(void);
static void (*const stack_startup_hook)(void) __attribute__((used)) = __stkinit;

long __stack = 32768;

#ifdef AN_RELEASE_VERSION
const char ami_notis_version[] = "$VER: AmiNotis " AN_RELEASE_VERSION;
#endif
