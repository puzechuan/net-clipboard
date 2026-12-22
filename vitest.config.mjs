import { cloudflareTest, readD1Migrations } from "@cloudflare/vitest-plugin";
import { defineConfig } from "vitest/config";

export default defineConfig({
	plugins: [
		cloudflareTest(async () => ({
			wrangler: { configPath: "./wrangler.jsonc" },
			miniflare: {
				// 每个测试文件使用隔离存储，这里把迁移内容注入测试运行时再在 setup 中应用
				bindings: {
					TEST_MIGRATIONS: await readD1Migrations("./migrations"),
					// 测试环境不真正发信：覆盖本地 .dev.vars 中的发信凭证
					MAIL_KEY: "",
					MAIL_USERNAME: "",
					MAIL_PASSWORD: "",
					MAIL_HOST: "",
				},
			},
		})),
	],
	test: {
		setupFiles: ["./test/setup.js"],
	},
});
