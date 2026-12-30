package org.bodriodroid.je8086;

import android.app.Activity;
import android.os.Bundle;
import android.widget.ScrollView;
import android.widget.TextView;

import java.io.File;

/**
 * Minimal launcher screen: JE-8086 itself is an AAP instrument plugin and is
 * played from an AAP host/DAW. This screen only explains where to put the
 * user's own JP-8000 ROM.
 */
public class MainActivity extends Activity {

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);

        File roms = new File(Je8086Application.dataDir(this), "roms");
        File banks = new File(Je8086Application.dataDir(this), "banks");
        String[] romFiles = roms.list();
        int romCount = romFiles == null ? 0 : romFiles.length;

        TextView text = new TextView(this);
        int pad = (int) (24 * getResources().getDisplayMetrics().density);
        text.setPadding(pad, pad, pad, pad);
        text.setTextSize(16);
        text.setText(
                "JE-8086 (AAP)\n\n"
                        + "Roland JP-8000 emulation as an AAP (Android Audio Plugin) "
                        + "instrument. Load it from an AAP host/DAW.\n\n"
                        + "No ROM is included. Put your own JP-8000 ROM (the eight OS "
                        + "update files _00001.mid to _00008.mid, or a full .bin dump) in:\n\n"
                        + roms.getAbsolutePath() + "\n\n"
                        + "Extra banks (.syx .mid .pat .pfm .j8k) go in:\n\n"
                        + banks.getAbsolutePath() + "\n\n"
                        + "Files currently in roms/: " + romCount + "\n\n"
                        + "After copying the ROM, remove JE-8086 from the host track "
                        + "and add it again so the engine rescans the folder.");

        ScrollView scroll = new ScrollView(this);
        scroll.addView(text);
        setContentView(scroll);
    }
}
