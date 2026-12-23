// Makes the app's icon from the picture src/apple/scripts/draw-icon.swift drew for the iPhone.
// Run by container/run.sh icon, or from the repository root: java src/android/scripts/draw-icon.java
import java.awt.Graphics2D;
import java.awt.RenderingHints;
import java.awt.image.BufferedImage;
import java.io.File;
import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Map;
import javax.imageio.ImageIO;

class DrawIcon {
    static final Path PICTURE =
        Path.of("src/apple/Kannu/Assets.xcassets/AppIcon.appiconset/icon-ios-1024.png");
    static final Path RESOURCES = Path.of("src/android/app/src/main/res");

    // An adaptive icon is 108 dp wide, of which a launcher shows the middle 72. The picture fills
    // those, so the jug stays inside the circle of 66 dp that no launcher's shape cuts.
    static final int LAYER = 108;
    static final int SHOWN = 72;
    static final Map<String, Double> DENSITIES =
        Map.of("mdpi", 1.0, "hdpi", 1.5, "xhdpi", 2.0, "xxhdpi", 3.0, "xxxhdpi", 4.0);

    // The jug is clay with a painted band. Red tells both from the sky, blue the one from the other.
    static final double BAND_RED = 232, CLAY_BLUE = 228, BAND_BLUE = 74;

    public static void main(String[] arguments) throws IOException {
        BufferedImage picture = ImageIO.read(PICTURE.toFile());
        BufferedImage jug = cutOut(picture, false);
        BufferedImage outline = cutOut(picture, true);
        for (var density : DENSITIES.entrySet()) {
            write(layer(jug, density.getValue()), density.getKey(), "ic_launcher_foreground");
            write(layer(outline, density.getValue()), density.getKey(), "ic_launcher_monochrome");
        }
        Files.createDirectories(RESOURCES.resolve("drawable"));
        Files.writeString(RESOURCES.resolve("drawable/ic_launcher_background.xml"), background(picture));
        System.out.println("Wrote the icon to " + RESOURCES);
    }

    /**
     * The jug without the sky behind it, or only its clay, for the icon a launcher draws in one
     * colour. The sky has one colour per row, which the row's first pixel shows.
     */
    static BufferedImage cutOut(BufferedImage picture, boolean clayOnly) {
        int size = picture.getWidth();
        BufferedImage result = new BufferedImage(size, size, BufferedImage.TYPE_INT_ARGB);
        for (int y = 0; y < size; y++) {
            int sky = picture.getRGB(0, y);
            double skyRed = channel(sky, 16);
            for (int x = 0; x < size; x++) {
                int pixel = picture.getRGB(x, y);
                double cover = clamp((channel(pixel, 16) - skyRed) / (BAND_RED - skyRed));
                if (cover == 0) continue;
                int color = 0;
                for (int shift = 16; shift >= 0; shift -= 8) {
                    double own = (channel(pixel, shift) - (1 - cover) * channel(sky, shift)) / cover;
                    color |= (int) Math.round(Math.clamp(own, 0, 255)) << shift;
                }
                if (clayOnly) {
                    cover *= clamp((channel(color, 0) - BAND_BLUE) / (CLAY_BLUE - BAND_BLUE));
                    color = 0xffffff;
                }
                result.setRGB(x, y, (int) Math.round(cover * 255) << 24 | color);
            }
        }
        return result;
    }

    static BufferedImage layer(BufferedImage jug, double scale) {
        int size = (int) Math.round(LAYER * scale);
        int shown = (int) Math.round(SHOWN * scale);
        BufferedImage current = jug;
        // Halved step by step, since one step to a tenth of the size skips most pixels.
        while (current.getWidth() / 2 >= shown) current = scaled(current, current.getWidth() / 2);
        current = scaled(current, shown);
        BufferedImage layer = new BufferedImage(size, size, BufferedImage.TYPE_INT_ARGB);
        Graphics2D graphics = layer.createGraphics();
        graphics.drawImage(current, (size - shown) / 2, (size - shown) / 2, null);
        graphics.dispose();
        return layer;
    }

    static BufferedImage scaled(BufferedImage image, int size) {
        BufferedImage result = new BufferedImage(size, size, BufferedImage.TYPE_INT_ARGB);
        Graphics2D graphics = result.createGraphics();
        graphics.setRenderingHint(RenderingHints.KEY_INTERPOLATION, RenderingHints.VALUE_INTERPOLATION_BILINEAR);
        graphics.drawImage(image, 0, 0, size, size, null);
        graphics.dispose();
        return result;
    }

    static String background(BufferedImage picture) {
        int margin = (LAYER - SHOWN) / 2;
        return """
            <!-- Written by scripts/draw-icon.java. -->
            <vector xmlns:android="http://schemas.android.com/apk/res/android"
                xmlns:aapt="http://schemas.android.com/aapt"
                android:width="%1$ddp"
                android:height="%1$ddp"
                android:viewportWidth="%1$d"
                android:viewportHeight="%1$d">
                <path android:pathData="M0,0h%1$dv%1$dh-%1$dz">
                    <aapt:attr name="android:fillColor">
                        <gradient
                            android:type="linear"
                            android:startX="0"
                            android:startY="%2$d"
                            android:endX="0"
                            android:endY="%3$d"
                            android:startColor="#%4$08X"
                            android:endColor="#%5$08X" />
                    </aapt:attr>
                </path>
            </vector>
            """.formatted(LAYER, margin, LAYER - margin, picture.getRGB(0, 0),
                picture.getRGB(0, picture.getHeight() - 1));
    }

    static void write(BufferedImage image, String density, String name) throws IOException {
        File file = RESOURCES.resolve("mipmap-" + density).resolve(name + ".png").toFile();
        Files.createDirectories(file.getParentFile().toPath());
        ImageIO.write(image, "png", file);
    }

    static double channel(int color, int shift) {
        return color >> shift & 0xff;
    }

    static double clamp(double value) {
        return Math.clamp(value, 0, 1);
    }
}
