// Repassa o cadastro de produtos ao back-end, adicionando a API key no servidor.
// Assim a chave nunca é enviada ao navegador.
export async function POST(request: Request) {
  const apiUrl = process.env.API_URL ?? "http://127.0.0.1:8000";
  const apiKey = process.env.API_KEY;

  if (!apiKey) {
    return Response.json(
      { detail: "API_KEY não configurada no servidor do front-end (frontend/.env.local)." },
      { status: 500 }
    );
  }

  try {
    const response = await fetch(`${apiUrl}/api/v1/products`, {
      method: "POST",
      headers: { "Content-Type": "application/json", "X-API-Key": apiKey },
      body: await request.text(),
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
