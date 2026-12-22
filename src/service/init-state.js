// 系统初始化状态：存在任意管理员账号即视为已初始化
export async function isInitialized(env) {
	const row = await env.DB.prepare("SELECT id FROM users WHERE is_admin = 1 LIMIT 1").first();
	return Boolean(row);
}
