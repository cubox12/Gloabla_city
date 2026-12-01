package com.globalcity.engine;

import android.app.NativeActivity;
import android.media.AudioAttributes;
import android.os.Bundle;
import android.speech.tts.TextToSpeech;

import java.util.ArrayDeque;
import java.util.Locale;

public final class GlobalCityActivity extends NativeActivity {
    private TextToSpeech speech;
    private boolean speechReady = false;
    private final ArrayDeque<VoiceRequest> pending = new ArrayDeque<>();

    private static final class VoiceRequest {
        final String text;
        final int speaker;
        VoiceRequest(String text, int speaker) {
            this.text = text;
            this.speaker = speaker;
        }
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        speech = new TextToSpeech(this, status -> {
            if (status != TextToSpeech.SUCCESS || speech == null) return;
            int language = speech.setLanguage(new Locale("es", "MX"));
            if (language == TextToSpeech.LANG_MISSING_DATA ||
                language == TextToSpeech.LANG_NOT_SUPPORTED) {
                language = speech.setLanguage(new Locale("es"));
            }
            if (language == TextToSpeech.LANG_MISSING_DATA ||
                language == TextToSpeech.LANG_NOT_SUPPORTED) return;
            speech.setAudioAttributes(new AudioAttributes.Builder()
                .setUsage(AudioAttributes.USAGE_GAME)
                .setContentType(AudioAttributes.CONTENT_TYPE_SPEECH)
                .build());
            speech.setSpeechRate(0.96f);
            speechReady = true;
            while (!pending.isEmpty()) {
                VoiceRequest request = pending.removeFirst();
                speakNow(request.text, request.speaker);
            }
        });
    }

    // JNI entry point. Native callbacks are marshalled to Android's UI thread.
    public void speakLine(final String text, final int speaker) {
        if (text == null || text.trim().isEmpty()) return;
        runOnUiThread(() -> {
            if (!speechReady || speech == null) {
                if (pending.size() >= 2) pending.removeFirst();
                pending.addLast(new VoiceRequest(text, speaker));
                return;
            }
            speakNow(text, speaker);
        });
    }

    private void speakNow(String text, int speaker) {
        if (speech == null || !speechReady) return;
        float variation = (float) ((speaker * 7) % 5) * 0.045f;
        speech.setPitch(speaker == 8 ? 0.96f : 0.90f + variation);
        speech.setSpeechRate(speaker == 8 ? 0.96f : 0.93f + (speaker % 3) * 0.025f);
        speech.speak(text, TextToSpeech.QUEUE_FLUSH, null,
            "global-city-voice-" + System.nanoTime());
    }

    @Override
    protected void onDestroy() {
        if (speech != null) {
            speech.stop();
            speech.shutdown();
            speech = null;
        }
        super.onDestroy();
    }
}
