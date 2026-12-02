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
	static inline var HEADER_H = 102.0;
	// Wordmark capital height and baseline (from the panel top), in panel pixels: the capitals sit
	// centred in the header with even space above and below.
	static inline var LOGO_CAP = 56.0;
	static inline var LOGO_BASE = 79.0;
	// Extra space between letters, in font units.
	static inline var LOGO_TRACK = 40.0;
	// Italic lean (tan of about 12 degrees), applied as a skew so no oblique font is embedded.
	static inline var LOGO_SKEW = 0.21;
	static inline var META_H = 32.0;
	static inline var ROW_H = 40.0;
	static inline var ROW_GAP = 6.0;
	static inline var ROW_TOP = 12.0;
	static inline var ROW_INSET = 12.0;
	static inline var MAX_ROWS = 10;
	static inline var WHITE = 0xFAF4F4;
	static inline var DARK_TEXT = 0x2A1012;
	static inline var NEON = 0xF08A8A;
	// Sunset on the "VI": violet at the top through pink and coral to gold at the bottom.
	static var SUNSET:Array<UInt> = [0xA24CFF, 0xEE4F9C, 0xFF7C5E, 0xFFCB6E];
	static var SUNSET_RATIOS:Array<Int> = [0, 85, 170, 255];

	var panel = new Shape();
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
		addChild(logo);

		drawLogo();
		var mid = Y + LOGO_BASE - LOGO_CAP * 0.5;
		logo.transform.matrix = new Matrix(1, 0, -LOGO_SKEW, 1, LOGO_SKEW * mid, 0);

		var metaY = Y + HEADER_H + 5;
		pageTitle = makeText(this, bold, 32, WHITE, X + 20, Y + 27, W - 40, 48, TextFormatAlign.CENTER);
		searchField = makeText(this, regular, 15, 0xF3C4C4, X + 20, metaY, W - 120, META_H, TextFormatAlign.LEFT);
		counter = makeText(this, bold, 15, 0xEDD6D6, X + W - 95, metaY, 75, META_H, TextFormatAlign.RIGHT);
		for (i in 0...MAX_ROWS) {
			var y = rowY(i) + 7;
			labels.push(makeText(this, bold, 18, WHITE, X + 27, y, W - 158, ROW_H, TextFormatAlign.LEFT));
			details.push(makeText(this, bold, 18, WHITE, X + W - 131, y, 104, ROW_H, TextFormatAlign.RIGHT));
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

	/**
	 * The "enVI" wordmark, drawn from the bold font's glyph outlines so the "VI" can take a gradient:
	 * a text field only fills in one colour. "en" is white, "VI" a sunset; dark copies underneath
	 * give it depth.
	 */
	function drawLogo() {
		var s = LOGO_CAP / 1493; // DejaVu Sans Bold capital height, in font units.
		var adv = [LogoGlyphs.SMALL_E_ADV, LogoGlyphs.SMALL_N_ADV, LogoGlyphs.CAP_V_ADV];
		// Ink runs from the "e" (left bearing 88) to the "I" (right edge at 573 of its advance).
		var ink = adv[0] + adv[1] + adv[2] + 3 * LOGO_TRACK + 573 - 88;
		var left = X + (W - ink * s) * 0.5 - 88 * s;
		var xs = [left];
		for (a in adv) xs.push(xs[xs.length - 1] + (a + LOGO_TRACK) * s);
		var base = Y + LOGO_BASE;
		var en = [LogoGlyphs.SMALL_E, LogoGlyphs.SMALL_N];
		var vi = [LogoGlyphs.CAP_V, LogoGlyphs.CAP_I];

		var layer = new Shape();
		logo.addChild(layer);
		var g = layer.graphics;
		for (dx in [-2.0, 2.0]) {
			fillGlyphs(g, en, xs, 0, dx, base + 3, s, 0x0A0506, 0.9);
			fillGlyphs(g, vi, xs, 2, dx, base + 3, s, 0x3C0F2A, 0.9);
		}
		fillGlyphs(g, vi, xs, 2, 0, base + 2, s, 0xC23A78, 1);
		fillGlyphs(g, en, xs, 0, 0, base, s, WHITE, 1);
		// Solid coral first, so the "VI" keeps a warm colour if a renderer skips gradient fills.
		fillGlyphs(g, vi, xs, 2, 0, base, s, 0xFF8A6A, 1);

		var top = base - LOGO_CAP;
		var box = new Matrix();
		box.createGradientBox(xs[3] + LogoGlyphs.CAP_I_ADV * s - xs[2], LOGO_CAP, Math.PI / 2 - 0.35, xs[2], top);
		for (i in 0...vi.length) {
			g.beginGradientFill(GradientType.LINEAR, SUNSET, [1, 1, 1, 1], SUNSET_RATIOS, box);
			glyph(g, vi[i], xs[2 + i], base, s);
			g.endFill();
		}
	}

	function fillGlyphs(g:Graphics, glyphs:Array<Array<Float>>, xs:Array<Float>, first:Int, dx:Float,
			base:Float, s:Float, color:Int, alpha:Float) {
		for (i in 0...glyphs.length) {
			g.beginFill(color, alpha);
			glyph(g, glyphs[i], xs[first + i] + dx, base, s);
			g.endFill();
		}
	}

	/** Traces one glyph (see LogoGlyphs): 0 moveTo, 1 lineTo, 2 curveTo; font y points up. */
	static function glyph(g:Graphics, d:Array<Float>, ox:Float, base:Float, s:Float) {
		var i = 0;
		while (i < d.length) {
			switch (Std.int(d[i])) {
				case 0:
					g.moveTo(ox + d[i + 1] * s, base - d[i + 2] * s);
					i += 3;
				case 1:
					g.lineTo(ox + d[i + 1] * s, base - d[i + 2] * s);
					i += 3;
				default:
					g.curveTo(ox + d[i + 1] * s, base - d[i + 2] * s, ox + d[i + 3] * s, base - d[i + 4] * s);
					i += 5;
			}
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
		panel.graphics.clear();
		rounded(X - 3, Y - 3, W + 6, height + 6, 20, NEON, 0.15);
		rounded(X, Y, W, height, 16, 0x120A0B, 0.96);
		rounded(X + 3, Y + 3, W - 6, HEADER_H + 12, 13, 0x2A1416);
		panel.graphics.beginFill(0x0E0808);
		panel.graphics.drawRect(X + 3, Y + HEADER_H, W - 6, META_H);
		panel.graphics.endFill();
		panel.graphics.lineStyle(1.5, NEON, 0.8);
		panel.graphics.drawRoundRect(X + 1, Y + 1, W - 2, height - 2, 16, 16);
		panel.graphics.lineStyle();

		for (i in 0...count) {
			var y = rowY(i);
			var selected = i == highlighted;
			if (selected) {
				rounded(X + ROW_INSET - 2, y - 2, W - 2 * ROW_INSET + 4, ROW_H + 4, 12, 0xF4A0A0, 0.42);
			}
			rounded(X + ROW_INSET, y, W - 2 * ROW_INSET, ROW_H, 10, selected ? 0xFBDADA : 0x2E1A1C);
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
			label.textColor = i == highlighted ? DARK_TEXT : WHITE;
			detail.textColor = i == highlighted ? DARK_TEXT : 0xF2B8B8;
		}
		if (count == 0) {
			labels[0].text = "No items";
			labels[0].textColor = WHITE;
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
	static inline var FILL = 0xE07A7A;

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
