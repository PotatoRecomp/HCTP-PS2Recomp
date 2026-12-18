package com.ps2recomp.android;

import android.app.AlertDialog;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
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

    public static List<SettingsMenu.ExtraTab> createTabs(SettingsMenu menu) {
        return Arrays.asList(new GameTab(), new CheatsTab(), new ModsTab(menu));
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
            menu.addSliderRow("Camera FOV", camFov, 0.75f, 1.40f,
                    val -> String.format(Locale.US, "%d%%", Math.round(val * 100f)),
                    (val, commit) -> {
                        float snapped = Math.round(val * 20f) / 20f;
                        camFov = snapped;
                        nativeSetCameraFov(snapped, commit);
                    });
            menu.addToggleRow("Crowd", showCrowd, v -> {
                showCrowd = v;
                nativeSetCrowd(v);
                menu.rebuildContent();
            });
            menu.addToggleRow("Camera Flash", cameraFlash, v -> {
                cameraFlash = v;
                nativeSetCameraFlash(v);
                menu.rebuildContent();
            });
            menu.addActionRow("Reset Game Options", "RESET", v -> {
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
                menu.addActionRow("Disable All", "RESET", v -> {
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
        public MenuIcons.Icon getIcon() {
            return MenuIcons.Icon.LAYERS;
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

            View installBtn = m.makeIconActionButton(MenuIcons.Icon.DOWNLOAD, "INSTALL", true, v ->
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
                                    : (res != null && res.startsWith("ERR|") ? res.substring(4) : "Install failed");
                            activity.runOnUiThread(() -> {
                                sync();
                                statusMsg = ok ? ("Installed: " + msg) : msg;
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

            View reloadBtn = m.makeIconActionButton(MenuIcons.Icon.REFRESH, "RELOAD", false, v -> {
                m.reloadTexturesFromNative();
                sync();
                statusMsg = null;
                m.rebuildContent();
            });
            LinearLayout.LayoutParams rlp = new LinearLayout.LayoutParams(m.dp(100), m.dp(34));
            rlp.rightMargin = m.dp(8);
            top.addView(reloadBtn, rlp);

            View snapBtn = m.makeIconActionButton(MenuIcons.Icon.CAMERA, "SNAPSHOT", false, v -> m.triggerTextureSnapshot());
            top.addView(snapBtn, new LinearLayout.LayoutParams(m.dp(116), m.dp(34)));
            contentBox.addView(top, new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));

            if (statusMsg != null && !statusMsg.isEmpty()) {
                TextView st = m.makeText(statusMsg, 12, SettingsMenu.TEXT_MUTED, false);
                st.setPadding(0, 0, 0, m.dp(8));
                contentBox.addView(st);
            }

            if (packs.length == 0) {
                TextView empty = m.makeText("No mod packs installed in textures/packs/", 12, SettingsMenu.TEXT_MUTED, false);
                empty.setPadding(0, m.dp(8), 0, m.dp(8));
                contentBox.addView(empty);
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
                    sub.append("Wrong game");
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
                            ? "Replace: Select Wrestler ▾"
                            : "Replace: " + modelTargetLabel + " ▾";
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
            labels[0] = "None (Disabled)";
            int checked = 0;
            for (int i = 0; i < rawSlots.length; i++) {
                String[] p = rawSlots[i].split("\t", -1);
                ids[i + 1] = p.length >= 1 ? p[0] : "";
                labels[i + 1] = p.length >= 2 ? p[1] : ids[i + 1];
                if (!ids[i + 1].isEmpty() && ids[i + 1].equals(currentTarget)) {
                    checked = i + 1;
                }
            }

            new AlertDialog.Builder(activity)
                    .setTitle("Replace Wrestler — " + packName)
                    .setSingleChoiceItems(labels, checked, (dialog, which) -> {
                        nativeSetModPackTarget(packId, ids[which]);
                        sync();
                        statusMsg = null;
                        menu.rebuildContent();
                        dialog.dismiss();
                    })
                    .setNegativeButton("Cancel", null)
                    .show();
        }
    }
}
