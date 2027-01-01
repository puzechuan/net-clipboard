(function () {
	"use strict";

	var doc = document;

	/* ---------- 移动端导航 ---------- */
	var navToggle = doc.getElementById("navToggle");
	var nav = doc.getElementById("primaryNav");

	function setNav(open) {
		if (!nav || !navToggle) return;
		nav.classList.toggle("is-open", open);
		navToggle.setAttribute("aria-expanded", open ? "true" : "false");
		navToggle.setAttribute("aria-label", open ? "收起导航菜单" : "展开导航菜单");
	}

	if (nav && navToggle) {
		navToggle.addEventListener("click", function () {
			setNav(!nav.classList.contains("is-open"));
		});
		nav.addEventListener("click", function (e) {
			if (e.target.closest("a")) setNav(false);
		});
		doc.addEventListener("keydown", function (e) {
			if (e.key === "Escape") setNav(false);
		});
		window.addEventListener("resize", function () {
			if (window.innerWidth > 900) setNav(false);
		});
	}

	/* ---------- 顶栏滚动阴影 ---------- */
	var topbar = doc.getElementById("topbar");
	function onScroll() {
		if (!topbar) return;
		topbar.classList.toggle("is-scrolled", window.scrollY > 8);
	}
	window.addEventListener("scroll", onScroll, { passive: true });
	onScroll();

	/* ---------- 首屏主按钮：按访问设备选择对应安装包 ---------- */
	var heroCta = doc.getElementById("heroCta");
	if (heroCta) {
		var ua = navigator.userAgent || "";
		var platform = "";
		if (/Android/i.test(ua)) platform = "android";
		else if (/Windows/i.test(ua)) platform = "windows";
		else if (/Linux/i.test(ua) && !/Android/i.test(ua)) platform = "linux";

		var labels = {
			windows: "下载 Windows 版",
			android: "下载 Android 版",
			linux: "下载 Linux 版",
		};

		if (platform) {
			var osLink = doc.querySelector('.os-item[data-os="' + platform + '"]');
			if (osLink && osLink.getAttribute("href")) {
				heroCta.setAttribute("href", osLink.getAttribute("href"));
				heroCta.textContent = labels[platform];
				heroCta.setAttribute("data-platform", platform);
			}
		}
	}

	/* ---------- 复制命令 ---------- */
	function fallbackCopy(text) {
		var ta = doc.createElement("textarea");
		ta.value = text;
		ta.setAttribute("readonly", "");
		ta.style.position = "fixed";
		ta.style.opacity = "0";
		doc.body.appendChild(ta);
		ta.select();
		var ok = false;
		try {
			ok = doc.execCommand("copy");
		} catch (err) {
			ok = false;
		}
		doc.body.removeChild(ta);
		return ok;
	}

	function markCopied(btn) {
		var original = btn.getAttribute("data-label") || btn.textContent;
		btn.setAttribute("data-label", original);
		btn.textContent = "已复制";
		btn.classList.add("is-copied");
		window.clearTimeout(btn._ncTimer);
		btn._ncTimer = window.setTimeout(function () {
			btn.textContent = original;
			btn.classList.remove("is-copied");
		}, 1800);
	}

	doc.addEventListener("click", function (e) {
		var btn = e.target.closest(".copy-btn");
		if (!btn) return;
		var text = btn.getAttribute("data-copy") || "";
		if (!text) return;

		if (navigator.clipboard && window.isSecureContext) {
			navigator.clipboard.writeText(text).then(
				function () {
					markCopied(btn);
				},
				function () {
					if (fallbackCopy(text)) markCopied(btn);
				},
			);
		} else if (fallbackCopy(text)) {
			markCopied(btn);
		}
	});

	/* ---------- 滚动显现 ---------- */
	var revealNodes = Array.prototype.slice.call(doc.querySelectorAll(".reveal"));
	var reduceMotion = window.matchMedia && window.matchMedia("(prefers-reduced-motion: reduce)").matches;

	if (!revealNodes.length) return;

	if (reduceMotion || !("IntersectionObserver" in window)) {
		revealNodes.forEach(function (el) {
			el.classList.add("is-visible");
		});
		return;
	}

	revealNodes.forEach(function (el) {
		var siblings = el.parentElement ? Array.prototype.indexOf.call(el.parentElement.children, el) : 0;
		el.style.transitionDelay = Math.min(siblings, 4) * 55 + "ms";
	});

	var observer = new IntersectionObserver(
		function (entries) {
			entries.forEach(function (entry) {
				if (!entry.isIntersecting) return;
				entry.target.classList.add("is-visible");
				observer.unobserve(entry.target);
			});
		},
		{ rootMargin: "0px 0px -8% 0px", threshold: 0.05 },
	);

	revealNodes.forEach(function (el) {
		observer.observe(el);
	});
})();
