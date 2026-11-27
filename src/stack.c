/* libnix switches small CLI stacks to this size before entering main. */
long __stack = 32768;

#ifdef AN_RELEASE_VERSION
const char ami_notis_version[] = "$VER: AmiNotis " AN_RELEASE_VERSION;
#endif
