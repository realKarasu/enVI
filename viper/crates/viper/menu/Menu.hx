// enVI trainer menu. Fixed text fields and solid Scaleform drawing primitives.
import flash.display.GradientType;
import flash.display.Graphics;
import flash.display.Shape;
import flash.display.Sprite;
import flash.geom.Matrix;
import flash.text.AntiAliasType;
import flash.text.Font;
import flash.text.GridFitType;
import flash.text.TextField;
import flash.text.TextFormat;
import flash.text.TextFormatAlign;

@:font("DejaVuSans.ttf", "\u0020-\u007E\u00A0-\u00FF\u2026\u203A")
class MenuFont extends Font {}

@:font("DejaVuSans-Bold.ttf", "\u0020-\u007E\u00A0-\u00FF\u2026\u203A")
class MenuFontBold extends Font {}

class MenuView extends Sprite {
	static inline var X = 48.0;
	static inline var Y = 42.0;
	static inline var W = 480.0;
	static inline var SCALE = 1.45;
	static inline var HEADER_H = 128.0;
	static inline var META_H = 32.0;
	static inline var ROW_H = 40.0;
	static inline var ROW_GAP = 6.0;
	static inline var ROW_TOP = 12.0;
	static inline var ROW_INSET = 12.0;
	static inline var MAX_ROWS = 10;
	static inline var WHITE = 0xFFFFFF;
	static inline var TEXT_WHITE = 0xF5F7FA;
	static inline var DARK_TEXT = 0x0A1020;
	static inline var BORDER = 0xFFFFFF;
	static var NAVY_GRAD:Array<UInt> = [0x090E1E, 0x182746];
	static var NAVY_RATIOS:Array<Int> = [0, 255];

	var panel = new Shape();
	var headerArt = new Shape();
	var logo = new Sprite();
	var pageTitle:TextField;
	var searchField:TextField;
	var counter:TextField;
	var labels:Array<TextField> = [];
	var details:Array<TextField> = [];

	public function new() {
		super();
		Font.registerFont(MenuFont);
		Font.registerFont(MenuFontBold);
		var regular = new MenuFont().fontName;
		var bold = new MenuFontBold().fontName;
		addChild(panel);
		addChild(headerArt);
		addChild(logo);

		drawHeaderArt();
		drawLogo();

		var metaY = Y + HEADER_H + 5;
		pageTitle = makeText(this, bold, 32, WHITE, X + 20, Y + 40, W - 40, 48, TextFormatAlign.CENTER);
		searchField = makeText(this, regular, 15, 0xA8BCDF, X + 20, metaY, W - 120, META_H, TextFormatAlign.LEFT);
		counter = makeText(this, bold, 15, 0xD2E0F5, X + W - 95, metaY, 75, META_H, TextFormatAlign.RIGHT);
		for (i in 0...MAX_ROWS) {
			var y = rowY(i) + 7;
			labels.push(makeText(this, bold, 18, TEXT_WHITE, X + 27, y, W - 158, ROW_H, TextFormatAlign.LEFT));
			details.push(makeText(this, bold, 18, TEXT_WHITE, X + W - 131, y, 104, ROW_H, TextFormatAlign.RIGHT));
		}

		scaleX = scaleY = SCALE;
		x = X * (1 - SCALE);
		y = Y * (1 - SCALE);
		visible = false;
	}

	function makeText(parent:Sprite, font:String, size:Int, color:Int, x:Float, y:Float,
			width:Float, height:Float, align:TextFormatAlign, value:String = ""):TextField {
		var field = new TextField();
		field.embedFonts = true;
		field.selectable = false;
		field.antiAliasType = AntiAliasType.ADVANCED;
		field.gridFitType = GridFitType.NONE;
		field.defaultTextFormat = new TextFormat(font, size, color, null, null, null, null, null, align);
		field.x = x;
		field.y = y;
		field.width = width;
		field.height = height;
		if (value.length > 0) field.text = value;
		parent.addChild(field);
		return field;
	}

	/** Draws the subtle dark-navy corner palm-frond silhouettes inside the header. */
	function drawHeaderArt() {
		var g = headerArt.graphics;
		var pad = 2.0;
		var iw = W - pad * 2;
		var ih = HEADER_H - pad * 2;
		var sx = iw / LogoGlyphs.SW;
		var sy = ih / LogoGlyphs.SH;
		g.beginFill(0x040710, 0.55);
		drawPolys(g, LogoGlyphs.PALM_POLYS, X + pad, Y + pad, sx, sy);
		g.endFill();
	}

	/**
	 * The upright "enVI" wordmark with palm-cutout "VI" logo, drawn as pure Scaleform even-odd vector
	 * polygons so it stays razor-sharp at any resolution without embedded bitmaps.
	 */
	function drawLogo() {
		var layer = new Shape();
		logo.addChild(layer);
		var g = layer.graphics;
		var pad = 2.0;
		var iw = W - pad * 2;
		var ih = HEADER_H - pad * 2;
		// Preserve exact 3.14:1 banner aspect ratio centered in the header
		var s = Math.min(iw / LogoGlyphs.SW, ih / LogoGlyphs.SH);
		var ox = X + pad + (iw - LogoGlyphs.SW * s) * 0.5;
		var oy = Y + pad + (ih - LogoGlyphs.SH * s) * 0.5;
		g.beginFill(WHITE, 1.0);
		drawPolys(g, LogoGlyphs.LOGO_POLYS, ox, oy, s, s);
		g.endFill();
	}

	static function drawPolys(g:Graphics, polys:Array<Array<Float>>, ox:Float, oy:Float, sx:Float, sy:Float) {
		for (p in polys) {
			if (p.length < 6) continue;
			g.moveTo(ox + p[0] * sx, oy + p[1] * sy);
			var i = 2;
			while (i < p.length) {
				g.lineTo(ox + p[i] * sx, oy + p[i + 1] * sy);
				i += 2;
			}
			g.lineTo(ox + p[0] * sx, oy + p[1] * sy);
		}
	}

	static inline function rowY(index:Int):Float {
		return Y + HEADER_H + META_H + ROW_TOP + index * (ROW_H + ROW_GAP);
	}

	function rounded(x:Float, y:Float, w:Float, h:Float, radius:Float, color:Int, alpha:Float = 1) {
		panel.graphics.beginFill(color, alpha);
		panel.graphics.drawRoundRect(x, y, w, h, radius, radius);
		panel.graphics.endFill();
	}

	function drawPanel(count:Int, highlighted:Int) {
		var height = rowY(count - 1) - Y + ROW_H + 14;
		var g = panel.graphics;
		g.clear();

		// Panel body: deep midnight navy
		g.beginFill(0x0B1020, 0.96);
		g.drawRect(X, Y, W, height);
		g.endFill();

		// Header background: solid navy fallback + smooth midnight-navy vertical gradient
		g.beginFill(0x0F1830, 1.0);
		g.drawRect(X + 1, Y + 1, W - 2, HEADER_H - 1);
		g.endFill();
		var box = new Matrix();
		box.createGradientBox(W - 2, HEADER_H - 1, Math.PI / 2, X + 1, Y + 1);
		g.beginGradientFill(GradientType.LINEAR, NAVY_GRAD, [1, 1], NAVY_RATIOS, box);
		g.drawRect(X + 1, Y + 1, W - 2, HEADER_H - 1);
		g.endFill();

		// Meta / counter strip right below the header
		g.beginFill(0x070B16, 1.0);
		g.drawRect(X + 1, Y + HEADER_H, W - 2, META_H);
		g.endFill();

		// Crisp single white divider below the header banner
		g.lineStyle(1.5, BORDER, 0.9);
		g.moveTo(X, Y + HEADER_H);
		g.lineTo(X + W, Y + HEADER_H);

		// ONE single crisp solid white outer border around the entire menu (no doubled borders)
		g.lineStyle(2.0, BORDER, 1.0);
		g.drawRect(X, Y, W, height);
		g.lineStyle();

		for (i in 0...count) {
			var y = rowY(i);
			var selected = i == highlighted;
			rounded(X + ROW_INSET, y, W - 2 * ROW_INSET, ROW_H, 8, selected ? WHITE : 0x162038);
		}
	}

	@:keep public function viper_set(titleText:String, search:String, counterText:String, rows:String,
			highlighted:Int, descriptionText:String):Bool {
		var isRoot = titleText == "enVI";
		var lines = rows == null || rows == "" ? [] : rows.split("\n");
		var count = Std.int(Math.min(lines.length, MAX_ROWS));
		drawPanel(count == 0 ? 1 : count, highlighted);

		logo.visible = isRoot;
		pageTitle.visible = !isRoot;
		pageTitle.text = isRoot || titleText == null ? "" : titleText;
		searchField.text = search == null || search.length == 0 ? "" : "Search: " + search + "_";
		counter.text = counterText == null ? "" : counterText;

		for (i in 0...MAX_ROWS) {
			var label = labels[i];
			var detail = details[i];
			label.visible = i < count || (count == 0 && i == 0);
			detail.visible = i < count;
			if (i >= count) continue;

			var parts = lines[i].split("\t");
			label.text = parts.length > 1 ? parts[1] : "";
			detail.text = switch (parts[0]) {
				case "s": "›";
				case "0": "[ ]";
				case "1": "[x]";
				default: parts.length > 2 ? parts[2] : "";
			};
			label.textColor = i == highlighted ? DARK_TEXT : TEXT_WHITE;
			detail.textColor = i == highlighted ? DARK_TEXT : 0xB8C9E8;
		}
		if (count == 0) {
			labels[0].text = "No items";
			labels[0].textColor = TEXT_WHITE;
		}
		visible = true;
		return true;
	}

	@:keep public function viper_hide():Bool {
		visible = false;
		return true;
	}
}

/**
 * The chat vote panel (Chaos mode): a heading and up to six bars on the right of the screen, each bar
 * filled by its share of the votes. Shown through `viper_vote` in the overlay instance of this movie,
 * independent of the menu.
 */
class VotePanel extends Sprite {
	static inline var W = 440.0;
	// Drawn at the panel's own origin; viper_vote places and scales the panel on the stage.
	static inline var X = 0.0;
	static inline var Y = 0.0;
	// Gaps to the screen's right and bottom edges, in 1080p pixels (above the bottom-right HUD).
	static inline var MARGIN_RIGHT = 48.0;
	static inline var MARGIN_BOTTOM = 170.0;
	static inline var HEAD_H = 52.0;
	static inline var ROW_H = 42.0;
	static inline var GAP = 12.0;
	static inline var MAX = 6;
	static inline var FILL = 0x4E89E8;

	var bars = new Shape();
	var head:TextField;
	var headShadow:TextField;
	var labels:Array<TextField> = [];
	var shadows:Array<TextField> = [];

	public function new(bold:String) {
		super();
		addChild(bars);
		headShadow = text(bold, 30, 0x000000, X + 2, Y + 2, W, HEAD_H, TextFormatAlign.CENTER);
		head = text(bold, 30, 0xFFFFFF, X, Y, W, HEAD_H, TextFormatAlign.CENTER);
		for (i in 0...MAX) {
			var y = rowY(i) + 8;
			shadows.push(text(bold, 20, 0x000000, X + 15, y + 1.5, W - 26, ROW_H, TextFormatAlign.LEFT));
			labels.push(text(bold, 20, 0xFFFFFF, X + 14, y, W - 26, ROW_H, TextFormatAlign.LEFT));
		}
		visible = false;
	}

	static inline function rowY(i:Int):Float {
		return Y + HEAD_H + 6 + i * (ROW_H + GAP);
	}

	function text(font:String, size:Int, color:Int, x:Float, y:Float, w:Float, h:Float, align:TextFormatAlign):TextField {
		var f = new TextField();
		f.embedFonts = true;
		f.selectable = false;
		f.antiAliasType = AntiAliasType.ADVANCED;
		f.gridFitType = GridFitType.NONE;
		f.defaultTextFormat = new TextFormat(font, size, color, null, null, null, null, null, align);
		f.x = x;
		f.y = y;
		f.width = w;
		f.height = h;
		addChild(f);
		return f;
	}

	/**
	 * Bottom-right of the stage, at the size it has on a 1080p screen. The overlay's view is as big as
	 * the game's UI, not this movie's 1920x1080, so fixed stage positions landed top-middle in game
	 * (2026-11-29): the stage's real size is read each time.
	 */
	function place(count:Int) {
		var sw = 1920.0;
		var sh = 1080.0;
		var st = flash.Lib.current.stage;
		if (st != null && st.stageWidth > 0 && st.stageHeight > 0) {
			sw = st.stageWidth;
			sh = st.stageHeight;
		}
		var s = sh / 1080.0;
		var h = HEAD_H + 6 + count * (ROW_H + GAP) - GAP;
		scaleX = scaleY = s;
		x = sw - (W + MARGIN_RIGHT) * s;
		y = sh - (h + MARGIN_BOTTOM) * s;
	}

	@:keep public function viper_vote(spec:String):Bool {
		if (spec == null || spec == "") {
			visible = false;
			return true;
		}
		var lines = spec.split(String.fromCharCode(10));
		head.text = lines[0];
		headShadow.text = lines[0];
		var count = Std.int(Math.min(lines.length - 1, MAX));
		place(count);
		bars.graphics.clear();
		for (i in 0...MAX) {
			var on = i < count;
			labels[i].visible = on;
			shadows[i].visible = on;
			if (!on) continue;
			var parts = lines[i + 1].split(String.fromCharCode(9));
			var fill = parts.length > 1 ? Std.parseFloat(parts[1]) : 0.0;
			if (Math.isNaN(fill) || fill < 0) fill = 0;
			if (fill > 1) fill = 1;
			var y = rowY(i);
			bars.graphics.beginFill(0x2A2A2E, 0.82);
			bars.graphics.drawRect(X, y, W, ROW_H);
			bars.graphics.endFill();
			if (fill > 0) {
				bars.graphics.beginFill(FILL, 0.95);
				bars.graphics.drawRect(X, y, W * fill, ROW_H);
				bars.graphics.endFill();
			}
			labels[i].text = parts[0];
			shadows[i].text = parts[0];
		}
		visible = true;
		return true;
	}
}

/** Static bridge for Scaleform's named Invoke callbacks. */
class MenuBridge {
	static var view:MenuView;
	static var vote:VotePanel;

	public static function attachVote(v:VotePanel):Void {
		vote = v;
	}

	public static function viper_vote(spec:String):Bool {
		return vote != null && vote.viper_vote(spec);
	}

	public static function attach(v:MenuView):Void {
		view = v;
	}

	public static function viper_set(titleText:String, search:String, counterText:String, rows:String,
			highlighted:Int, descriptionText:String):Bool {
		return view != null && view.viper_set(titleText, search, counterText, rows, highlighted, descriptionText);
	}

	public static function viper_hide():Bool {
		return view != null && view.viper_hide();
	}
}

class Menu {
	public static function main() {
		var view = new MenuView();
		MenuBridge.attach(view);
		flash.Lib.current.addChild(view);
		// After MenuView, which registers the fonts.
		var vote = new VotePanel(new MenuFontBold().fontName);
		MenuBridge.attachVote(vote);
		flash.Lib.current.addChild(vote);
	}
}
