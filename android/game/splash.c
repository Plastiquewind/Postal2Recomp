/* The picture the PC game shows while it starts, for GameActivity.showSplash: the game's warning, or Paradise Lost's own
 * picture. It comes from the player's files, so it is in the language the player installed. */
#include "host.h"
#include <jni.h>
#include <stdlib.h>

extern uint8_t *game_picture(const char *game, const char *name, size_t *size);

JNIEXPORT jbyteArray JNICALL PORT_JNI(GameActivity, nativeSplash)(JNIEnv *env, jclass type, jboolean paradise_lost)
{
    (void)type;
    const char *game = getenv("PORT_PART_GAME");
    if (!game || game[0] != '/') game = PORT_GAME_STORAGE "/game";
    size_t size = 0;
    uint8_t *data = game_picture(game, paradise_lost ? "/Paradise Lost/System/ParadiseLostSplash.bmp" : "/System/Postal2Splash.bmp", &size);
    jbyteArray result = data ? (*env)->NewByteArray(env, (jsize)size) : NULL;
    if (result) (*env)->SetByteArrayRegion(env, result, 0, (jsize)size, (const jbyte *)data);
    free(data);
    return result;
}
