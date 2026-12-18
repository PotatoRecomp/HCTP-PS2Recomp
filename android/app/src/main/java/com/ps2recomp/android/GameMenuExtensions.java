package com.ps2recomp.android;

import android.content.Intent;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.RenderEffect;
import android.graphics.Shader;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.StateListDrawable;
import android.net.Uri;
import android.os.Build;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.TextView;

import java.util.Arrays;
import java.util.List;
import java.util.Locale;

public final class GameMenuExtensions {

    private static native float[] nativeGetGameOptions();
    private static native void nativeSetCameraFov(float val, boolean save);
    private static native void nativeSetCrowd(boolean val);
    private static native void nativeSetCameraFlash(boolean val);
    private static native void nativeResetGameOptions();

    private static native String[] nativeGetCheatLabels();
    private static native String[] nativeGetCheatSections();
    private static native boolean[] nativeGetCheatValues();
    private static native void nativeSetCheat(int idx, boolean val);
    private static native void nativeResetCheats();

    private static native String[] nativeGetModPacks();
    private static native String[] nativeGetModTargetSlots();
    private static native boolean nativeSetModPackTarget(String id, String targetId);
    private static native void nativeSetModPackEnabled(String id, boolean enabled);
    private static native boolean nativeDeleteModPack(String id);
    private static native boolean nativeMoveModPack(String id, int delta);
    private static native String nativeInstallModPack(String path);

    private static final String URL_GITHUB = "https://github.com/PotatoRecomp/HCTP-PS2Recomp";
    private static final String URL_DONATE = "https://sociabuzz.com/datfooldive/tribe";

    public static List<SettingsMenu.ExtraTab> createTabs(SettingsMenu menu) {
        return Arrays.asList(new GameTab(), new CheatsTab(), new ModsTab(menu));
    }

    public static View createStartupSplash(GameActivity activity, Runnable onDone) {
        final float density = activity.getResources().getDisplayMetrics().density;
        final boolean[] dismissing = {false};

        FrameLayout root = new FrameLayout(activity);
        root.setBackgroundColor(0xFF07090F);
        root.setClickable(true);
        root.setFocusable(true);

        int bgResId = activity.getResources().getIdentifier("splash_bg", "drawable", activity.getPackageName());
        if (bgResId != 0) {
            ImageView bg = new ImageView(activity);
            bg.setScaleType(ImageView.ScaleType.CENTER_CROP);
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
                bg.setImageResource(bgResId);
                bg.setRenderEffect(RenderEffect.createBlurEffect(18f, 18f, Shader.TileMode.CLAMP));
            } else {
                Bitmap blurred = createBlurredSplashBg(activity, bgResId);
                if (blurred != null) bg.setImageBitmap(blurred);
                else bg.setImageResource(bgResId);
            }
            bg.setScaleX(1.12f);
            bg.setScaleY(1.12f);
            root.addView(bg, new FrameLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        }

        View scrim = new View(activity);
        scrim.setBackground(new GradientDrawable(
                GradientDrawable.Orientation.TOP_BOTTOM,
                new int[]{0x8806080E, 0x6E06080E, 0xCC06080E, 0xF506080E}));
        root.addView(scrim, new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));

        LinearLayout content = new LinearLayout(activity);
        content.setOrientation(LinearLayout.VERTICAL);
        content.setPadding(Math.round(40f * density), Math.round(24f * density),
                Math.round(40f * density), Math.round(24f * density));
        root.addView(content, new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));

        content.addView(new View(activity), new LinearLayout.LayoutParams(1, 0, 1f));

        TextView title = splashText(activity, UiLang.str(activity, R.string.splash_title),
                24f, 0xFFF4F6FA, true);
        content.addView(title, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        TextView msg = splashText(activity, UiLang.str(activity, R.string.splash_body),
                13.5f, 0xFFD4DBE8, false);
        msg.setLineSpacing(Math.round(4f * density), 1.0f);
        LinearLayout.LayoutParams mlp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        mlp.topMargin = Math.round(10f * density);
        content.addView(msg, mlp);

        LinearLayout updateBanner = new LinearLayout(activity);
        updateBanner.setOrientation(LinearLayout.HORIZONTAL);
        updateBanner.setGravity(Gravity.CENTER_VERTICAL);
        updateBanner.setBackground(splashBox(0xE0141926, SettingsMenu.ACCENT, density));
        updateBanner.setPadding(Math.round(12f * density), Math.round(8f * density),
                Math.round(10f * density), Math.round(8f * density));
        updateBanner.setVisibility(View.GONE);
        LinearLayout.LayoutParams ulp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        ulp.topMargin = Math.round(14f * density);
        content.addView(updateBanner, ulp);

        LinearLayout actions = new LinearLayout(activity);
        actions.setOrientation(LinearLayout.HORIZONTAL);
        actions.setGravity(Gravity.CENTER_VERTICAL);
        LinearLayout.LayoutParams alp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        alp.topMargin = Math.round(20f * density);

        final int btnH = Math.round(36f * density);
        final int gap = Math.round(10f * density);

        View githubBtn = makeSplashButton(activity, density, MenuIcons.Icon.GITHUB,
                UiLang.str(activity, R.string.splash_github), false,
                v -> openSplashUrl(activity, URL_GITHUB));
        LinearLayout.LayoutParams glp = new LinearLayout.LayoutParams(Math.round(124f * density), btnH);
        glp.rightMargin = gap;
        actions.addView(githubBtn, glp);

        View donateBtn = makeSplashButton(activity, density, MenuIcons.Icon.HEART,
                UiLang.str(activity, R.string.splash_donate), false,
                v -> openSplashUrl(activity, URL_DONATE));
        actions.addView(donateBtn, new LinearLayout.LayoutParams(Math.round(124f * density), btnH));

        actions.addView(new View(activity), new LinearLayout.LayoutParams(0, 1, 1f));

        View continueBtn = makeSplashButton(activity, density, MenuIcons.Icon.PLAY,
                UiLang.str(activity, R.string.splash_continue), true, v -> {
                    if (dismissing[0]) return;
                    dismissing[0] = true;
                    root.animate().alpha(0f).setDuration(150).withEndAction(onDone).start();
                });
        actions.addView(continueBtn, new LinearLayout.LayoutParams(Math.round(144f * density), btnH));

        content.addView(actions, alp);

        UpdateChecker.checkOnce(activity, info -> {
            if (!dismissing[0] && root.getParent() != null) {
                populateUpdateBanner(activity, updateBanner, density, info);
                updateBanner.setVisibility(View.VISIBLE);
            } else {
                showFloatingUpdateNotice(activity, density, info);
            }
        });
        return root;
    }

    private static Bitmap createBlurredSplashBg(GameActivity activity, int resId) {
        try {
            BitmapFactory.Options opts = new BitmapFactory.Options();
            opts.inSampleSize = 4;
            Bitmap src = BitmapFactory.decodeResource(activity.getResources(), resId, opts);
            if (src == null) return null;
            int w = src.getWidth(), h = src.getHeight();
            int[] a = new int[w * h];
            int[] b = new int[w * h];
            src.getPixels(a, 0, w, 0, 0, w, h);
            src.recycle();
            for (int pass = 0; pass < 2; pass++) {
                splashBoxBlurH(a, b, w, h, 8);
                splashBoxBlurV(b, a, w, h, 8);
            }
            return Bitmap.createBitmap(a, w, h, Bitmap.Config.ARGB_8888);
        } catch (Throwable ignored) {
            return null;
        }
    }

    private static void splashBoxBlurH(int[] src, int[] dst, int w, int h, int r) {
        int div = r * 2 + 1;
        for (int y = 0; y < h; y++) {
            int row = y * w, sr = 0, sg = 0, sb = 0;
            for (int i = -r; i <= r; i++) {
                int c = src[row + Math.max(0, Math.min(w - 1, i))];
                sr += (c >> 16) & 0xFF; sg += (c >> 8) & 0xFF; sb += c & 0xFF;
            }
            for (int x = 0; x < w; x++) {
                dst[row + x] = 0xFF000000 | ((sr / div) << 16) | ((sg / div) << 8) | (sb / div);
                int add = src[row + Math.min(w - 1, x + r + 1)];
                int sub = src[row + Math.max(0, x - r)];
                sr += ((add >> 16) & 0xFF) - ((sub >> 16) & 0xFF);
                sg += ((add >> 8) & 0xFF) - ((sub >> 8) & 0xFF);
                sb += (add & 0xFF) - (sub & 0xFF);
            }
        }
    }

    private static void splashBoxBlurV(int[] src, int[] dst, int w, int h, int r) {
        int div = r * 2 + 1;
        for (int x = 0; x < w; x++) {
            int sr = 0, sg = 0, sb = 0;
            for (int i = -r; i <= r; i++) {
                int c = src[Math.max(0, Math.min(h - 1, i)) * w + x];
                sr += (c >> 16) & 0xFF; sg += (c >> 8) & 0xFF; sb += c & 0xFF;
            }
            for (int y = 0; y < h; y++) {
                dst[y * w + x] = 0xFF000000 | ((sr / div) << 16) | ((sg / div) << 8) | (sb / div);
                int add = src[Math.min(h - 1, y + r + 1) * w + x];
                int sub = src[Math.max(0, y - r) * w + x];
                sr += ((add >> 16) & 0xFF) - ((sub >> 16) & 0xFF);
                sg += ((add >> 8) & 0xFF) - ((sub >> 8) & 0xFF);
                sb += (add & 0xFF) - (sub & 0xFF);
            }
        }
    }

    private static void populateUpdateBanner(GameActivity activity, LinearLayout banner,
                                             float density, UpdateChecker.Info info) {
        banner.removeAllViews();
        LinearLayout txtCol = new LinearLayout(activity);
        txtCol.setOrientation(LinearLayout.VERTICAL);

        String prefix = UiLang.str(activity, R.string.update_available);
        String ver = (info.versionName != null && !info.versionName.isEmpty())
                ? prefix + " \u2014 v" + info.versionName
                : prefix;
        txtCol.addView(splashText(activity, ver, 12f, SettingsMenu.TEXT_PRIMARY, true));

        boolean isId = UiLang.isIndonesian(activity);
        String note = isId && !info.notesId.isEmpty() ? info.notesId : info.notesEn;
        if (!note.isEmpty()) {
            TextView ntv = splashText(activity, note, 11.5f, SettingsMenu.TEXT_MUTED, false);
            LinearLayout.LayoutParams nlp = new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            nlp.topMargin = Math.round(2f * density);
            txtCol.addView(ntv, nlp);
        }

        LinearLayout.LayoutParams tlp = new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        tlp.rightMargin = Math.round(10f * density);
        banner.addView(txtCol, tlp);

        View updBtn = makeSplashButton(activity, density, MenuIcons.Icon.DOWNLOAD,
                UiLang.str(activity, R.string.update_download), true,
                v -> openSplashUrl(activity, info.url));
        banner.addView(updBtn, new LinearLayout.LayoutParams(
                Math.round(118f * density), Math.round(30f * density)));
    }

    private static void showFloatingUpdateNotice(GameActivity activity, float density, UpdateChecker.Info info) {
        ViewGroup content = (ViewGroup) activity.findViewById(android.R.id.content);
        if (content == null) return;

        LinearLayout card = new LinearLayout(activity);
        card.setOrientation(LinearLayout.HORIZONTAL);
        card.setGravity(Gravity.CENTER_VERTICAL);
        card.setBackground(splashBox(SettingsMenu.BG_PANEL, SettingsMenu.ACCENT, density));
        card.setPadding(Math.round(12f * density), Math.round(8f * density),
                Math.round(10f * density), Math.round(8f * density));
        card.setClickable(true);

        populateUpdateBanner(activity, card, density, info);

        View closeBtn = makeSplashButton(activity, density, null,
                UiLang.str(activity, R.string.update_later), false,
                v -> content.removeView(card));
        LinearLayout.LayoutParams clp = new LinearLayout.LayoutParams(
                Math.round(68f * density), Math.round(30f * density));
        clp.leftMargin = Math.round(6f * density);
        card.addView(closeBtn, clp);

        FrameLayout.LayoutParams lp = new FrameLayout.LayoutParams(
                Math.round(460f * density), ViewGroup.LayoutParams.WRAP_CONTENT,
                Gravity.TOP | Gravity.CENTER_HORIZONTAL);
        lp.topMargin = Math.round(12f * density);
        content.addView(card, lp);
    }

    private static View makeSplashButton(GameActivity activity, float density,
                                         MenuIcons.Icon icon, String label,
                                         boolean primary, View.OnClickListener onClick) {
        LinearLayout btn = new LinearLayout(activity);
        btn.setOrientation(LinearLayout.HORIZONTAL);
        btn.setGravity(Gravity.CENTER);
        StateListDrawable bg = new StateListDrawable();
        bg.addState(new int[]{android.R.attr.state_pressed},
                splashBox(SettingsMenu.BTN_PRESSED, 0x55FFFFFF, density));
        bg.addState(new int[0], splashBox(
                primary ? SettingsMenu.ACCENT : 0xB8121722,
                primary ? SettingsMenu.ACCENT : 0x38FFFFFF, density));
        btn.setBackground(bg);
        btn.setClickable(true);
        btn.setOnClickListener(onClick);

        if (icon != null) {
            MenuIcons.IconView iv = new MenuIcons.IconView(activity, icon, SettingsMenu.TEXT_PRIMARY);
            LinearLayout.LayoutParams ilp = new LinearLayout.LayoutParams(
                    Math.round(14f * density), Math.round(14f * density));
            ilp.rightMargin = Math.round(7f * density);
            btn.addView(iv, ilp);
        }

        TextView tv = splashText(activity, label, 12f, SettingsMenu.TEXT_PRIMARY, true);
        tv.setLetterSpacing(0.08f);
        tv.setIncludeFontPadding(false);
        btn.addView(tv);
        return btn;
    }

    private static GradientDrawable splashBox(int fill, int border, float density) {
        GradientDrawable d = new GradientDrawable();
        d.setColor(fill);
        if (border != 0) d.setStroke(Math.max(1, Math.round(1f * density)), border);
        return d;
    }

    private static TextView splashText(GameActivity activity, String text, float sp, int color, boolean bold) {
        TextView t = new TextView(activity);
        t.setText(text);
        t.setTextSize(TypedValue.COMPLEX_UNIT_SP, sp);
        t.setTextColor(color);
        if (bold) t.setTypeface(Typeface.DEFAULT_BOLD);
        return t;
    }

    private static void openSplashUrl(GameActivity activity, String url) {
        try {
            activity.startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(url)));
        } catch (Throwable ignored) {}
    }

    private static final class GameTab implements SettingsMenu.ExtraTab {
        private float camFov = 1.0f;
        private boolean showCrowd = true;
        private boolean cameraFlash = true;

        @Override
        public String getTitle() {
            return "Games";
        }

        @Override
        public String getTitle(SettingsMenu menu) {
            return menu.str(R.string.tab_games);
        }

        @Override
        public MenuIcons.Icon getIcon() {
            return MenuIcons.Icon.SLIDERS;
        }

        @Override
        public void sync() {
            try {
                float[] v = nativeGetGameOptions();
                if (v != null && v.length >= 3) {
                    camFov = Math.max(0.75f, Math.min(1.40f, v[0]));
                    showCrowd = v[1] > 0.5f;
                    cameraFlash = v[2] > 0.5f;
                }
            } catch (Throwable ignored) {}
        }

        @Override
        public void buildContent(SettingsMenu menu) {
            menu.addSliderRow(menu.str(R.string.opt_camera_fov), camFov, 0.75f, 1.40f,
                    val -> String.format(Locale.US, "%d%%", Math.round(val * 100f)),
                    (val, commit) -> {
                        float snapped = Math.round(val * 20f) / 20f;
                        camFov = snapped;
                        nativeSetCameraFov(snapped, commit);
                    });
            menu.addToggleRow(menu.str(R.string.opt_crowd), showCrowd, v -> {
                showCrowd = v;
                nativeSetCrowd(v);
                menu.rebuildContent();
            });
            menu.addToggleRow(menu.str(R.string.opt_camera_flash), cameraFlash, v -> {
                cameraFlash = v;
                nativeSetCameraFlash(v);
                menu.rebuildContent();
            });
            menu.addActionRow(menu.str(R.string.opt_reset_game), menu.str(R.string.btn_reset), v -> {
                nativeResetGameOptions();
                sync();
                menu.rebuildContent();
            });
        }
    }

    private static int parseIntSafe(String s) {
        try {
            return Integer.parseInt(s);
        } catch (Throwable ignored) {
            return 0;
        }
    }

    private static final class CheatsTab implements SettingsMenu.ExtraTab {
        private String[] labels = new String[0];
        private String[] sections = new String[0];
        private boolean[] values = new boolean[0];

        @Override
        public String getTitle() {
            return "Cheats";
        }

        @Override
        public String getTitle(SettingsMenu menu) {
            return menu.str(R.string.tab_cheats);
        }

        @Override
        public MenuIcons.Icon getIcon() {
            return MenuIcons.Icon.BOLT;
        }

        @Override
        public boolean isVisible() {
            return Math.min(labels.length, values.length) > 0;
        }

        @Override
        public void sync() {
            try {
                String[] l = nativeGetCheatLabels();
                String[] s = nativeGetCheatSections();
                boolean[] v = nativeGetCheatValues();
                labels = l != null ? l : new String[0];
                sections = s != null ? s : new String[0];
                values = v != null ? v : new boolean[0];
            } catch (Throwable ignored) {
                labels = new String[0];
                sections = new String[0];
                values = new boolean[0];
            }
        }

        @Override
        public void buildContent(SettingsMenu menu) {
            int count = Math.min(labels.length, values.length);
            String lastSec = "";
            for (int i = 0; i < count; i++) {
                final int idx = i;
                String sec = (i < sections.length && sections[i] != null) ? sections[i] : "";
                if (!sec.isEmpty() && !sec.equals(lastSec)) {
                    menu.addSectionHeader(sec);
                    lastSec = sec;
                }
                menu.addToggleRow(labels[i], values[i], v -> {
                    values[idx] = v;
                    nativeSetCheat(idx, v);
                    menu.rebuildContent();
                });
            }
            if (count > 0) {
                menu.addActionRow(menu.str(R.string.opt_disable_all), menu.str(R.string.btn_reset), v -> {
                    nativeResetCheats();
                    sync();
                    menu.rebuildContent();
                });
            }
        }
    }

    private static final class ModsTab implements SettingsMenu.ExtraTab {
        private final SettingsMenu menu;
        private String[] packs = new String[0];
        private String statusMsg = null;

        ModsTab(SettingsMenu menu) {
            this.menu = menu;
        }

        @Override
        public String getTitle() {
            return "Mods";
        }

        @Override
        public String getTitle(SettingsMenu menu) {
            return menu.str(R.string.tab_mods);
        }

        @Override
        public MenuIcons.Icon getIcon() {
            return MenuIcons.Icon.LAYERS;
        }

        @Override
        public boolean hostsTextures() {
            return true;
        }

        @Override
        public void sync() {
            try {
                String[] p = nativeGetModPacks();
                packs = p != null ? p : new String[0];
            } catch (Throwable ignored) {
                packs = new String[0];
            }
        }

        @Override
        public void buildContent(SettingsMenu m) {
            GameActivity activity = m.getActivity();
            LinearLayout contentBox = m.getContentBox();

            LinearLayout top = new LinearLayout(activity);
            top.setOrientation(LinearLayout.HORIZONTAL);
            top.setGravity(Gravity.CENTER_VERTICAL);
            top.setPadding(0, m.dp(6), 0, m.dp(10));

            View installBtn = m.makeIconActionButton(MenuIcons.Icon.DOWNLOAD, m.str(R.string.btn_install), true, v ->
                    activity.pickZipFile(new GameActivity.ZipPickCallback() {
                        @Override
                        public void onPicked(String tempFilePath) {
                            String res;
                            try {
                                res = nativeInstallModPack(tempFilePath);
                            } catch (Throwable t) {
                                res = "ERR|Native error";
                            }
                            final boolean ok = res != null && res.startsWith("OK|");
                            final String msg = ok ? res.substring(3)
                                    : (res != null && res.startsWith("ERR|") ? res.substring(4) : m.str(R.string.shaders_install_failed));
                            activity.runOnUiThread(() -> {
                                sync();
                                statusMsg = ok ? m.str(R.string.shaders_installed, msg) : msg;
                                if (menu.isOpen()) menu.rebuildContent();
                            });
                        }

                        @Override
                        public void onError(String message) {
                            statusMsg = message;
                            if (menu.isOpen()) menu.rebuildContent();
                        }
                    }));
            LinearLayout.LayoutParams ilp = new LinearLayout.LayoutParams(m.dp(106), m.dp(34));
            ilp.rightMargin = m.dp(8);
            top.addView(installBtn, ilp);

            View reloadBtn = m.makeIconActionButton(MenuIcons.Icon.REFRESH, m.str(R.string.btn_reload), false, v -> {
                m.reloadTexturesFromNative();
                sync();
                statusMsg = null;
                m.rebuildContent();
            });
            LinearLayout.LayoutParams rlp = new LinearLayout.LayoutParams(m.dp(112), m.dp(34));
            rlp.rightMargin = m.dp(8);
            top.addView(reloadBtn, rlp);

            View snapBtn = m.makeIconActionButton(MenuIcons.Icon.CAMERA, m.str(R.string.btn_snapshot), false, v -> m.triggerTextureSnapshot());
            top.addView(snapBtn, new LinearLayout.LayoutParams(m.dp(116), m.dp(34)));
            contentBox.addView(top, new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));

            if (statusMsg != null && !statusMsg.isEmpty()) {
                TextView st = m.makeText(statusMsg, 12, SettingsMenu.TEXT_MUTED, false);
                st.setPadding(0, 0, 0, m.dp(8));
                contentBox.addView(st);
            }

            if (packs.length == 0) {
                TextView empty = m.makeText(m.str(R.string.mods_empty), 12, SettingsMenu.TEXT_MUTED, false);
                empty.setPadding(0, m.dp(8), 0, m.dp(8));
                contentBox.addView(empty);
                m.addTexturesSection(false);
                return;
            }

            for (int pi = 0; pi < packs.length; pi++) {
                String[] parts = packs[pi].split("\t", -1);
                if (parts.length < 7) continue;
                final String id = parts[0];
                final String name = parts[1];
                final String author = parts[2];
                final String version = parts[3];
                final int texCount = parseIntSafe(parts[4]);
                final boolean enabled = "1".equals(parts[5]);
                final boolean mismatch = "1".equals(parts[6]);
                final int modCount = parts.length >= 8 ? parseIntSafe(parts[7]) : 0;
                final int modelKind = parts.length >= 9 ? parseIntSafe(parts[8]) : 0;
                final String modelTarget = parts.length >= 10 ? parts[9] : "";
                final String modelTargetLabel = parts.length >= 11 ? parts[10] : "";

                LinearLayout row = m.makeCardRow();
                LinearLayout labels = new LinearLayout(activity);
                labels.setOrientation(LinearLayout.VERTICAL);
                labels.addView(m.makeText(name, 13, mismatch ? SettingsMenu.TEXT_MUTED : SettingsMenu.TEXT_PRIMARY, enabled && !mismatch));

                StringBuilder sub = new StringBuilder();
                if (mismatch) {
                    sub.append(m.str(R.string.mods_wrong_game));
                } else {
                    if (!author.isEmpty()) sub.append(author);
                    if (!version.isEmpty()) {
                        if (sub.length() > 0) sub.append(" • ");
                        sub.append("v").append(version);
                    }
                    if (modelKind == 1) {
                        if (sub.length() > 0) sub.append(" • ");
                        sub.append("3D PACH");
                    } else if (modelKind == 2) {
                        if (sub.length() > 0) sub.append(" • ");
                        sub.append("3D GLB");
                    }
                    if (texCount > 0 || (modCount == 0 && modelKind == 0)) {
                        if (sub.length() > 0) sub.append(" • ");
                        sub.append(texCount).append(" tex");
                    }
                    if (modCount > 0) {
                        if (sub.length() > 0) sub.append(" • ");
                        sub.append(modCount).append(modCount == 1 ? " mod" : " mods");
                    }
                }
                labels.addView(m.makeText(sub.toString(), 11, SettingsMenu.TEXT_MUTED, false));

                if (!mismatch && modelKind > 0) {
                    String targetTxt = modelTargetLabel.isEmpty()
                            ? m.str(R.string.mods_replace_select)
                            : m.str(R.string.mods_replace_target, modelTargetLabel);
                    TextView targetBtn = m.makeActionButton(targetTxt, !modelTarget.isEmpty(),
                            v -> showTargetPicker(activity, id, name, modelTarget));
                    targetBtn.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11);
                    targetBtn.setPadding(m.dp(8), m.dp(2), m.dp(8), m.dp(2));
                    LinearLayout.LayoutParams tglp = new LinearLayout.LayoutParams(
                            ViewGroup.LayoutParams.WRAP_CONTENT, m.dp(26));
                    tglp.topMargin = m.dp(4);
                    labels.addView(targetBtn, tglp);
                }
                row.addView(labels, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

                if (packs.length > 1) {
                    final boolean canUp = pi > 0;
                    View upBtn = m.makeIconButton(MenuIcons.Icon.CHEVRON_UP, false, v -> {
                        if (canUp && nativeMoveModPack(id, -1)) {
                            sync();
                            m.rebuildContent();
                        }
                    });
                    if (!canUp) upBtn.setAlpha(0.35f);
                    LinearLayout.LayoutParams ulp = new LinearLayout.LayoutParams(m.dp(30), m.dp(30));
                    ulp.rightMargin = m.dp(4);
                    row.addView(upBtn, ulp);

                    final boolean canDown = pi + 1 < packs.length;
                    View dnBtn = m.makeIconButton(MenuIcons.Icon.CHEVRON_DOWN, false, v -> {
                        if (canDown && nativeMoveModPack(id, 1)) {
                            sync();
                            m.rebuildContent();
                        }
                    });
                    if (!canDown) dnBtn.setAlpha(0.35f);
                    LinearLayout.LayoutParams dlp = new LinearLayout.LayoutParams(m.dp(30), m.dp(30));
                    dlp.rightMargin = m.dp(6);
                    row.addView(dnBtn, dlp);
                }

                TextView togBtn = m.makeActionButton(enabled ? "ON" : "OFF", enabled && !mismatch, v -> {
                    if (!mismatch) {
                        nativeSetModPackEnabled(id, !enabled);
                        sync();
                        statusMsg = null;
                        m.rebuildContent();
                    }
                });
                LinearLayout.LayoutParams tlp = new LinearLayout.LayoutParams(m.dp(56), m.dp(30));
                tlp.rightMargin = m.dp(6);
                row.addView(togBtn, tlp);

                row.addView(m.makeIconButton(MenuIcons.Icon.TRASH, true, v -> {
                    nativeDeleteModPack(id);
                    sync();
                    statusMsg = null;
                    m.rebuildContent();
                }), new LinearLayout.LayoutParams(m.dp(34), m.dp(30)));
            }
            m.addTexturesSection(false);
        }

        private void showTargetPicker(GameActivity activity, final String packId,
                                      final String packName, final String currentTarget) {
            String[] rawSlots = null;
            try {
                rawSlots = nativeGetModTargetSlots();
            } catch (Throwable ignored) {}
            if (rawSlots == null || rawSlots.length == 0) return;

            final String[] ids = new String[rawSlots.length + 1];
            final String[] labels = new String[rawSlots.length + 1];
            ids[0] = "";
            labels[0] = menu.str(R.string.mods_picker_none);
            int checked = 0;
            for (int i = 0; i < rawSlots.length; i++) {
                String[] p = rawSlots[i].split("\t", -1);
                ids[i + 1] = p.length >= 1 ? p[0] : "";
                labels[i + 1] = p.length >= 2 ? p[1] : ids[i + 1];
                if (!ids[i + 1].isEmpty() && ids[i + 1].equals(currentTarget)) {
                    checked = i + 1;
                }
            }

            UiDialog.showSingleChoice(activity,
                    menu.str(R.string.mods_picker_title, packName),
                    labels, checked, menu.str(R.string.mods_picker_cancel), which -> {
                        nativeSetModPackTarget(packId, ids[which]);
                        sync();
                        statusMsg = null;
                        menu.rebuildContent();
                    });
        }
    }
}
