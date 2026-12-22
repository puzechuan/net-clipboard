import { createHash } from "node:crypto";
import { cloudflareTest, readD1Migrations } from "@cloudflare/vitest-plugin";
import { defineConfig } from "vitest/config";

// 测试专用初始化密钥（与 test/index.spec.js 中的值保持一致）
const TEST_INIT_KEY = "test-init-key";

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
					// 测试使用独立的初始化密钥摘要，避免把真实密钥写进测试文件
					INIT_SECRET_SHA256: createHash("sha256").update(TEST_INIT_KEY).digest("hex"),
				},
			},
		})),
	],
	test: {
		setupFiles: ["./test/setup.js"],
	},
});
