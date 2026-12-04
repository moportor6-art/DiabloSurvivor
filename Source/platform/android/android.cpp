#include "init.hpp"
#include "mpq/mpq_reader.hpp"

#include <jni.h>
#ifdef USE_SDL3
#include <SDL3/SDL_system.h>
#else
#include <SDL_system.h>
#endif

namespace devilution {
namespace {

bool AreExtraFontsOutOfDateForMpqPath(const char *mpqPath)
{
	std::expected<MpqArchive, std::string> archive = MpqArchive::Open(mpqPath);
	return archive.has_value() && AreExtraFontsOutOfDate(*archive);
}

} // namespace
} // namespace devilution

namespace devilution {

/** Diablo Survivor: abre el buscador de actualizaciones de la app (Updater.java). */
void AndroidBuscarActualizaciones()
{
	JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
	jobject activity = (jobject)SDL_AndroidGetActivity();
	if (env == nullptr || activity == nullptr)
		return;
	jclass clazz = env->GetObjectClass(activity);
	jmethodID metodo = env->GetStaticMethodID(clazz, "buscarActualizaciones", "()V");
	if (metodo != nullptr)
		env->CallStaticVoidMethod(clazz, metodo);
	if (env->ExceptionCheck())
		env->ExceptionClear();
	env->DeleteLocalRef(clazz);
	env->DeleteLocalRef(activity);
}

} // namespace devilution

extern "C" {
JNIEXPORT jboolean JNICALL Java_org_diasurgical_devilutionx_DevilutionXSDLActivity_areFontsOutOfDate(JNIEnv *env, jclass cls, jstring fonts_mpq)
{
	const char *mpqPath = env->GetStringUTFChars(fonts_mpq, nullptr);
	bool outOfDate = devilution::AreExtraFontsOutOfDateForMpqPath(mpqPath);
	env->ReleaseStringUTFChars(fonts_mpq, mpqPath);
	return outOfDate;
}
}
