// Cloudflare Pages 高级模式 Worker：
// 1. 静态资源仍由 Pages 的 ASSETS 提供；
// 2. 对 HTML 页面按访问地区替换 __DOWNLOAD_BASE__：中国大陆优先 Gitee，其他地区优先 GitHub。
const DOWNLOAD_BASE_GITEE = "https://gitee.com/kiopu/net-clipboard/releases/download/v1.0.0";
const DOWNLOAD_BASE_GITHUB = "https://github.com/puzechuan/net-clipboard/releases/download/v1.0.0";
const PLACEHOLDER = "__DOWNLOAD_BASE__";

export default {
	async fetch(request, env) {
		const response = await env.ASSETS.fetch(request);
		const contentType = response.headers.get("content-type") || "";
		if (request.method === "HEAD" || !contentType.includes("text/html")) return response;

		const html = await response.text();
		if (!html.includes(PLACEHOLDER)) return response;

		const country = request.cf && request.cf.country;
		const base = country && country !== "CN" ? DOWNLOAD_BASE_GITHUB : DOWNLOAD_BASE_GITEE;
		const headers = new Headers(response.headers);
		headers.delete("content-length");
		headers.delete("etag");
		headers.set("cache-control", "public, max-age=0, must-revalidate");
		return new Response(html.split(PLACEHOLDER).join(base), { status: response.status, headers });
	},
};
