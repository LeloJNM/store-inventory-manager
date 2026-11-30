// Repassa o cadastro de produtos ao back-end, adicionando a API key no servidor.
// Assim a chave nunca é enviada ao navegador.

const forbidden = (detail: string) => Response.json({ detail }, { status: 403 });

// Aceita apenas pedidos vindos do próprio dashboard (mesma origem).
function isSameOrigin(request: Request): boolean {
  const origin = request.headers.get("origin");
  const host = request.headers.get("host");
  if (!origin || !host) return false;
  try {
    return new URL(origin).host === host;
  } catch {
    return false;
  }
}

interface NewProduct {
  name: string;
  qr_code: string;
  quantity: number;
}

// Repassa só os campos esperados, com tipos validados.
function parseProduct(data: unknown): NewProduct | null {
  if (typeof data !== "object" || data === null) return null;
  const { name, qr_code, quantity } = data as Record<string, unknown>;
  if (typeof name !== "string" || !name.trim()) return null;
  if (typeof qr_code !== "string" || !qr_code.trim()) return null;
  if (typeof quantity !== "number" || !Number.isInteger(quantity) || quantity < 0) return null;
  return { name: name.trim(), qr_code: qr_code.trim(), quantity };
}

export async function POST(request: Request) {
  // Exigir JSON força o navegador a fazer preflight CORS em pedidos de outros sites.
  if (!request.headers.get("content-type")?.startsWith("application/json")) {
    return forbidden("Content-Type deve ser application/json.");
  }
  if (!isSameOrigin(request)) {
    return forbidden("Origem não permitida.");
  }

  const apiUrl = process.env.API_URL ?? "http://127.0.0.1:8000";
  const apiKey = process.env.API_KEY;

  if (!apiKey) {
    return Response.json(
      { detail: "API_KEY não configurada no servidor do front-end (frontend/.env.local)." },
      { status: 500 }
    );
  }

  const product = parseProduct(await request.json().catch(() => null));
  if (!product) {
    return Response.json(
      { detail: "Dados inválidos: informe nome, código e uma quantidade inteira não negativa." },
      { status: 400 }
    );
  }

  try {
    const response = await fetch(`${apiUrl}/api/v1/products`, {
      method: "POST",
      headers: { "Content-Type": "application/json", "X-API-Key": apiKey },
      body: JSON.stringify(product),
    });
    const body = await response.text();
    return new Response(body, {
      status: response.status,
      headers: { "Content-Type": response.headers.get("Content-Type") ?? "application/json" },
    });
  } catch {
    return Response.json(
      { detail: "Erro de conexão com o servidor. Verifique se o Back-end está rodando." },
      { status: 502 }
    );
  }
}
