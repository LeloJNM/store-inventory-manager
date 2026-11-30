"use client";

import { useEffect, useState } from "react";
import { Package, Wifi, WifiOff, ScanLine, AlertTriangle, Clock, CheckCircle2, History, Plus, X } from "lucide-react";

interface ScanData {
  code: string;
  found: boolean;
  product_name?: string;
  message?: string;
  timestamp?: string;
}

export default function Dashboard() {
  const [lastScan, setLastScan] = useState<ScanData | null>(null);
  const [scanHistory, setScanHistory] = useState<ScanData[]>([]);
  const [isConnected, setIsConnected] = useState(false);

  // Estados do modal de novo produto
  const [isModalOpen, setIsModalOpen] = useState(false);
  const [newProduct, setNewProduct] = useState({ name: '', qr_code: '', quantity: 1 });
  const [formStatus, setFormStatus] = useState({ type: '', message: '' });

  useEffect(() => {
    // Puxa o link do túnel (ngrok/localhost) das variáveis de ambiente
    const wsUrl = process.env.NEXT_PUBLIC_WS_URL || "ws://127.0.0.1:8000/ws";
    const ws = new WebSocket(wsUrl);

    ws.onopen = () => setIsConnected(true);
    ws.onclose = () => setIsConnected(false);
    
    ws.onmessage = (event) => {
      console.log("📦 PACOTE CRU RECEBIDO:", event.data);

      try {
        let parsedData = event.data;
        if (typeof event.data === "string") {
            parsedData = JSON.parse(event.data);
            if (typeof parsedData === "string") {
                parsedData = JSON.parse(parsedData);
            }
        }

        console.log("🔍 DADOS DESEMPACOTADOS:", parsedData);

        const isFound = parsedData.found === true || parsedData.found === "true";

        const newScan = {
          code: parsedData.code || "N/A",
          found: isFound,
          product_name: parsedData.product_name || "Desconhecido",
          message: parsedData.message || "",
          timestamp: new Date().toLocaleTimeString('pt-BR')
        };
        
        setLastScan(newScan);
        setScanHistory(prev => [newScan, ...prev].slice(0, 5));

      } catch (error) {
        console.error("❌ ERRO AO LER O PACOTE:", error);
      }
    };

    return () => ws.close();
  }, []);

  // Função para enviar o novo produto para a API
  const handleCreateProduct = async (e: React.FormEvent) => {
    e.preventDefault();
    setFormStatus({ type: 'loading', message: 'Salvando no banco de dados...' });

    try {
      // A rota /api/products do Next.js adiciona a API key no servidor
      const response = await fetch("/api/products", {
        method: "POST",
        headers: {
          "Content-Type": "application/json"
        },
        body: JSON.stringify({
          name: newProduct.name,
          qr_code: newProduct.qr_code,
          quantity: Number(newProduct.quantity)
        })
      });

      if (response.ok) {
        setFormStatus({ type: 'success', message: 'Produto cadastrado com sucesso!' });
        
        setTimeout(() => {
          setIsModalOpen(false);
          setNewProduct({ name: '', qr_code: '', quantity: 1 });
          setFormStatus({ type: '', message: '' });
        }, 2000);
      } else {
        const errorData = await response.json();
        setFormStatus({ type: 'error', message: errorData.detail || 'Já existe um produto com este QR Code.' });
      }
    } catch (error) {
      setFormStatus({ type: 'error', message: 'Erro de conexão com o servidor. Verifique se o Back-end está rodando.' });
    }
  };

  return (
    <div className="min-h-screen bg-slate-50 text-slate-800 p-4 md:p-8 font-sans">
      <div className="max-w-6xl mx-auto space-y-6">
        
        {/* Cabeçalho */}
        <header className="flex flex-col sm:flex-row justify-between items-start sm:items-center bg-white p-6 rounded-2xl shadow-sm border border-slate-200 gap-4">
          <div>
            <h1 className="text-3xl font-extrabold tracking-tight text-slate-900">EstoqueManager</h1>
            <p className="text-slate-500 font-medium mt-1">Monitoramento de Scanner em Tempo Real</p>
          </div>
          <div className="flex items-center gap-4">
            <button 
              onClick={() => setIsModalOpen(true)}
              className="flex items-center gap-2 px-5 py-2.5 bg-indigo-600 hover:bg-indigo-700 text-white rounded-full font-bold text-sm transition-colors shadow-sm"
            >
              <Plus size={18} />
              Novo Produto
            </button>

            <div className={`flex items-center gap-2 px-5 py-2.5 rounded-full font-bold text-sm transition-colors ${isConnected ? 'bg-emerald-100 text-emerald-700 border border-emerald-200' : 'bg-rose-100 text-rose-700 border border-rose-200'}`}>
              {isConnected ? <Wifi size={18} /> : <WifiOff size={18} className="animate-pulse" />}
              {isConnected ? "Sistema Online" : "Desconectado"}
            </div>
          </div>
        </header>

        <div className="grid grid-cols-1 lg:grid-cols-3 gap-6">
          
          {/* Área Principal - Último Scan */}
          <div className="lg:col-span-2 bg-white rounded-2xl shadow-sm border border-slate-200 overflow-hidden flex flex-col">
            <div className="p-4 bg-slate-100/50 border-b border-slate-200 flex items-center gap-2">
              <ScanLine size={18} className="text-slate-500" />
              <h2 className="font-semibold text-slate-700">Leitura Atual</h2>
            </div>
            
            <div className="flex-1 p-8 flex flex-col items-center justify-center min-h-[400px]">
              {!lastScan ? (
                <div className="flex flex-col items-center text-slate-400 space-y-6">
                  <div className="p-8 bg-slate-100 rounded-full animate-pulse">
                    <ScanLine size={64} className="text-slate-400" />
                  </div>
                  <p className="text-xl font-medium text-slate-500">Aguardando câmera da ESP-CAM...</p>
                </div>
              ) : (
                <div className={`w-full max-w-lg p-10 rounded-3xl border-2 transition-all duration-500 transform scale-100 ${lastScan.found ? 'border-emerald-400 bg-emerald-50 shadow-emerald-100 shadow-xl' : 'border-rose-400 bg-rose-50 shadow-rose-100 shadow-xl'}`}>
                  <div className="flex flex-col items-center text-center space-y-6">
                    
                    {lastScan.found ? (
                      <>
                        <div className="bg-emerald-500 p-6 rounded-2xl text-white shadow-lg shadow-emerald-200">
                          <Package size={56} strokeWidth={1.5} />
                        </div>
                        <div>
                          <h2 className="text-3xl font-extrabold text-emerald-900 leading-tight">{lastScan.product_name}</h2>
                          <p className="text-emerald-700 font-mono mt-3 bg-emerald-100/50 py-1 px-3 rounded-lg inline-block text-lg border border-emerald-200">
                            {lastScan.code}
                          </p>
                        </div>
                        <div className="flex items-center gap-2 bg-emerald-600 text-white px-6 py-2 rounded-full font-bold shadow-md">
                          <CheckCircle2 size={20} />
                          {lastScan.message || "Estoque Atualizado!"}
                        </div>
                      </>
                    ) : (
                      <>
                        <div className="bg-rose-500 p-6 rounded-2xl text-white shadow-lg shadow-rose-200">
                          <AlertTriangle size={56} strokeWidth={1.5} />
                        </div>
                        <div>
                          <h2 className="text-3xl font-extrabold text-rose-900 leading-tight">Produto Desconhecido</h2>
                          <p className="text-rose-700 font-mono mt-3 bg-rose-100/50 py-1 px-3 rounded-lg inline-block text-lg border border-rose-200">
                            {lastScan.code}
                          </p>
                          <p className="text-rose-600 font-medium mt-4 bg-white/50 p-3 rounded-xl">{lastScan.message}</p>
                        </div>
                      </>
                    )}

                  </div>
                </div>
              )}
            </div>
          </div>

          {/* Sidebar - Histórico de Scans */}
          <div className="bg-white rounded-2xl shadow-sm border border-slate-200 flex flex-col h-full max-h-[500px] lg:max-h-none">
            <div className="p-4 bg-slate-100/50 border-b border-slate-200 flex items-center justify-between">
              <div className="flex items-center gap-2">
                <History size={18} className="text-slate-500" />
                <h2 className="font-semibold text-slate-700">Últimas Leituras</h2>
              </div>
              <span className="text-xs font-bold bg-slate-200 text-slate-600 px-2 py-1 rounded-md">{scanHistory.length}</span>
            </div>
            
            <div className="p-4 overflow-y-auto flex-1">
              {scanHistory.length === 0 ? (
                <div className="h-full flex flex-col items-center justify-center text-slate-400 space-y-3">
                  <Clock size={32} className="opacity-50" />
                  <p className="text-sm">Nenhum histórico ainda</p>
                </div>
              ) : (
                <div className="space-y-3">
                  {scanHistory.map((scan, index) => (
                    <div key={index} className={`p-4 rounded-xl border flex items-start gap-3 transition-all ${scan.found ? 'bg-emerald-50/50 border-emerald-100' : 'bg-rose-50/50 border-rose-100'}`}>
                      <div className="mt-1">
                        {scan.found ? <CheckCircle2 size={18} className="text-emerald-500" /> : <AlertTriangle size={18} className="text-rose-500" />}
                      </div>
                      <div className="flex-1 min-w-0">
                        <p className={`font-bold truncate ${scan.found ? 'text-emerald-900' : 'text-rose-900'}`}>
                          {scan.found ? scan.product_name : 'Desconhecido'}
                        </p>
                        <p className={`text-xs font-mono truncate ${scan.found ? 'text-emerald-600' : 'text-rose-600'}`}>
                          {scan.code}
                        </p>
                      </div>
                      <div className="text-xs font-medium text-slate-400 whitespace-nowrap">
                        {scan.timestamp}
                      </div>
                    </div>
                  ))}
                </div>
              )}
            </div>
          </div>

        </div>
      </div>

      {/* MODAL DE CADASTRO DE PRODUTO */}
      {isModalOpen && (
        <div className="fixed inset-0 bg-slate-900/50 backdrop-blur-sm flex items-center justify-center z-50 p-4">
          <div className="bg-white rounded-3xl shadow-2xl w-full max-w-md overflow-hidden animate-in fade-in zoom-in-95 duration-200">
            <div className="flex justify-between items-center p-6 border-b border-slate-100">
              <h2 className="text-xl font-bold text-slate-800">Cadastrar Produto</h2>
              <button onClick={() => setIsModalOpen(false)} className="text-slate-400 hover:text-slate-600 transition-colors">
                <X size={24} />
              </button>
            </div>
            
            <form onSubmit={handleCreateProduct} className="p-6 space-y-4">
              <div>
                <label className="block text-sm font-semibold text-slate-700 mb-1">Nome do Produto</label>
                <input 
                  type="text" 
                  required
                  placeholder="Ex: Alicate de Corte"
                  className="w-full px-4 py-3 rounded-xl border border-slate-200 focus:ring-2 focus:ring-indigo-500 focus:border-indigo-500 outline-none transition-all"
                  value={newProduct.name}
                  onChange={(e) => setNewProduct({...newProduct, name: e.target.value})}
                />
              </div>

              <div>
                <label className="block text-sm font-semibold text-slate-700 mb-1">Código (QR Code)</label>
                <input 
                  type="text" 
                  required
                  placeholder="Ex: PROD-003-ALICATE"
                  className="w-full px-4 py-3 rounded-xl border border-slate-200 focus:ring-2 focus:ring-indigo-500 focus:border-indigo-500 outline-none transition-all font-mono"
                  value={newProduct.qr_code}
                  onChange={(e) => setNewProduct({...newProduct, qr_code: e.target.value})}
                />
              </div>

              <div>
                <label className="block text-sm font-semibold text-slate-700 mb-1">Quantidade Inicial</label>
                <input 
                  type="number" 
                  required
                  min="0"
                  className="w-full px-4 py-3 rounded-xl border border-slate-200 focus:ring-2 focus:ring-indigo-500 focus:border-indigo-500 outline-none transition-all"
                  value={newProduct.quantity}
                  onChange={(e) => setNewProduct({...newProduct, quantity: Number(e.target.value)})}
                />
              </div>

              {/* Mensagem de Status */}
              {formStatus.message && (
                <div className={`p-3 rounded-lg text-sm font-medium ${
                  formStatus.type === 'success' ? 'bg-emerald-100 text-emerald-700' : 
                  formStatus.type === 'error' ? 'bg-rose-100 text-rose-700' : 
                  'bg-indigo-50 text-indigo-700'
                }`}>
                  {formStatus.message}
                </div>
              )}

              <div className="pt-4 flex gap-3">
                <button 
                  type="button" 
                  onClick={() => setIsModalOpen(false)}
                  className="flex-1 px-4 py-3 rounded-xl font-bold text-slate-600 bg-slate-100 hover:bg-slate-200 transition-colors"
                >
                  Cancelar
                </button>
                <button 
                  type="submit" 
                  disabled={formStatus.type === 'loading'}
                  className="flex-1 px-4 py-3 rounded-xl font-bold text-white bg-indigo-600 hover:bg-indigo-700 transition-colors disabled:opacity-50"
                >
                  {formStatus.type === 'loading' ? 'Salvando...' : 'Salvar Produto'}
                </button>
              </div>
            </form>
          </div>
        </div>
      )}

    </div>
  );
}