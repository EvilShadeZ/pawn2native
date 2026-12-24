// Two versions that only differ in one number inside the code, to test that a changed .amx isn't mixed up.
native printf(const format[], {Float, _}:...);
#if !defined VERSION
	#define VERSION 1
#endif
main()
{
	printf("version start");
	printf("version %d", VERSION);
	printf("version end");
}
