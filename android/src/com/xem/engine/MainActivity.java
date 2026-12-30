package com.xem.engine;

import android.app.Activity;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.os.Bundle;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.TextView;

/**
 * Minimal native-runtime showcase: loads libxem.so (the XEM engine) and asks
 * it to simulate + render a scene on-device, then displays the PNG frame.
 */
public class MainActivity extends Activity {
    static {
        System.loadLibrary("xem");
    }

    private native byte[] nativeRenderFrame();

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        final TextView status = new TextView(this);
        status.setText("XEM Engine — starting native runtime…");
        status.setPadding(24, 24, 24, 24);
        final ImageView image = new ImageView(this);
        image.setLayoutParams(new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, 0, 1f));
        root.addView(status);
        root.addView(image);
        setContentView(root);

        new Thread(new Runnable() {
            @Override
            public void run() {
                byte[] png = null;
                String error = null;
                try {
                    png = nativeRenderFrame();
                } catch (Throwable t) {
                    error = t.toString();
                }
                final byte[] bytes = png;
                final String err = error;
                runOnUiThread(new Runnable() {
                    @Override
                    public void run() {
                        if (err != null) {
                            status.setText("Native runtime error: " + err);
                            return;
                        }
                        if (bytes == null || bytes.length == 0) {
                            status.setText("Native runtime returned no frame");
                            return;
                        }
                        Bitmap bmp = BitmapFactory.decodeByteArray(bytes, 0, bytes.length);
                        if (bmp != null) {
                            image.setImageBitmap(bmp);
                            status.setText("XEM Engine native runtime (arm64) — frame rendered on-device");
                        } else {
                            status.setText("Frame decode failed");
                        }
                    }
                });
            }
        }).start();
    }
}
