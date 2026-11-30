import json
from fastapi import APIRouter, UploadFile, File, Depends, HTTPException
from sqlalchemy.ext.asyncio import AsyncSession
from app.services.qr_service import process_image_and_decode
from app.services import product_service
from app.services.websocket_manager import manager
from app.dependencies import get_api_key
from app.database import get_db

router = APIRouter(prefix="/api/v1/scan", tags=["Scan"])

@router.post("")
async def scan_qr_code(
    file: UploadFile = File(...),
    api_key: str = Depends(get_api_key),
    db: AsyncSession = Depends(get_db)
):
    # Valida se é uma imagem aceita
    if file.content_type not in ["image/jpeg", "image/png"]:
        raise HTTPException(status_code=400, detail="O arquivo deve ser uma imagem JPEG ou PNG")
    
    file_bytes = await file.read()
    qr_data = await process_image_and_decode(file_bytes)
    
    if qr_data:
        product = await product_service.get_product_by_qr(db, qr_data)
        
        if product:
            resultado_sucesso = {
                "code": qr_data, 
                "found": True, 
                "product_name": product.name,
                "message": "Estoque Atualizado!"
            }
            # Aqui está a mágica de volta: empacotando como texto antes de enviar
            await manager.broadcast(json.dumps(resultado_sucesso))
            return resultado_sucesso
        
        resultado_erro = {
            "code": qr_data, 
            "found": False, 
            "message": "Produto desconhecido no sistema"
        }
        await manager.broadcast(json.dumps(resultado_erro))
        return resultado_erro
    
    resultado_vazio = {
        "code": "N/A", 
        "found": False, 
        "message": "Nenhum QR Code legível na imagem"
    }
    await manager.broadcast(json.dumps(resultado_vazio))
    return resultado_vazio