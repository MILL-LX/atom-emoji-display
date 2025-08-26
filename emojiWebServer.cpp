#include <M5AtomS3.h>       
#include <M5Unified.h>
#include <WiFi.h>
#include <WebServer.h>
#include <WebSocketsServer.h>
#include <SPIFFS.h>  

/*
UPDATE THESE WITH THE ONES DESCRIBED ON THE .toml FILE OR USE YOUR WIFI CREDENTIALS
*/
const char* ssid = "MySSID";
const char* password = "MyPassword";

WebServer server(3000);
WebSocketsServer webSocket(81);

const int RESOLUTION = 128;
const int CHUNK_SIZE = 4096;
const int TOTAL_PIXELS = RESOLUTION * RESOLUTION;
const int TOTAL_CHUNKS = (TOTAL_PIXELS * 2 + CHUNK_SIZE - 1) / CHUNK_SIZE;

uint16_t imageBuffer[RESOLUTION * RESOLUTION];
int chunksReceived = 0;
bool receivingImage = false;

int colorMode = 1; // 0=direct, 1=byte swap, 2=RGB->BGR, 3=byte swap + RGB->BGR
int animationFrame = 0;

const char* EMOJI_FILE = "/last_emoji.txt";

// Função para salvar chunks no arquivo
void saveEmojiChunks(const uint16_t* buffer) {
  File file = SPIFFS.open(EMOJI_FILE, "w");
  if (!file) {
    Serial.println("Erro ao criar arquivo para salvar emoji");
    return;
  }
  
  // Salva os dados como bytes
  file.write((uint8_t*)buffer, TOTAL_PIXELS * sizeof(uint16_t));
  file.close();
  Serial.println("Emoji salvo no arquivo");
}

// Função para carregar chunks do arquivo
bool loadEmojiChunks(uint16_t* buffer) {
  if (!SPIFFS.exists(EMOJI_FILE)) {
    Serial.println("Arquivo de emoji não existe");
    return false;
  }
  
  File file = SPIFFS.open(EMOJI_FILE, "r");
  if (!file) {
    Serial.println("Erro ao abrir arquivo de emoji");
    return false;
  }
  
  size_t bytesRead = file.read((uint8_t*)buffer, TOTAL_PIXELS * sizeof(uint16_t));
  file.close();
  
  if (bytesRead == TOTAL_PIXELS * sizeof(uint16_t)) {
    Serial.println("Emoji carregado do arquivo");
    return true;
  } else {
    Serial.printf("Erro: esperado %d bytes, lido %d bytes\n", TOTAL_PIXELS * sizeof(uint16_t), bytesRead);
    return false;
  }
}

// Função para apagar o arquivo de emoji
void deleteEmojiFile() {
  if (SPIFFS.exists(EMOJI_FILE)) {
    SPIFFS.remove(EMOJI_FILE);
    Serial.println("Arquivo de emoji apagado");
  }
}

// Função para exibir o último emoji salvo e apagar o arquivo
void displayLastEmoji() {
  if (loadEmojiChunks(imageBuffer)) {
    // Aplica correção de cor e flip
    for(int i = 0; i < TOTAL_PIXELS; i++) {
      imageBuffer[i] = correctColor(imageBuffer[i]);
    }
    flipVertical(imageBuffer, RESOLUTION, RESOLUTION);
    M5.Display.pushImage(0, 0, RESOLUTION, RESOLUTION, imageBuffer);
    Serial.println("Último emoji exibido na inicialização");
    
    // Apaga automaticamente o arquivo após carregar
    deleteEmojiFile();
    Serial.println("Arquivo apagado automaticamente após carregamento");
  } else {
    // Se não há emoji salvo, mostra tela preta
    M5.Display.fillScreen(BLACK);
    M5.Display.setTextColor(WHITE);
    M5.Display.drawString("Sem emoji", 30, 50);
    M5.Display.drawString("salvo", 45, 70);
  }
}

void waitingAnimation() {
  M5.Display.fillScreen(0x000000); // Fundo preto
  
  //coordenadas do centro
  int centerX = RESOLUTION / 2;
  int centerY = RESOLUTION / 2;
  
  //circulos para a rotacao e espera
  const int numDots = 8;
  const int radius = 30;
  const int dotSize = 6;
  
  for(int i = 0; i < numDots; i++) {
    float angle = (2.0 * PI * i / numDots) + (animationFrame * 0.3);
    int x = centerX + cos(angle) * radius;
    int y = centerY + sin(angle) * radius;
    
    // Fade effect - dots get dimmer based on position
    int brightness = 255 - (i * 25);
    if(brightness < 80) brightness = 80;
    
    uint16_t color = M5.Display.color565(brightness, brightness, 255);
    M5.Display.fillCircle(x, y, dotSize, color);
  }
  M5.Display.setTextColor(WHITE);
  M5.Display.setTextSize(1);
  String progressText = "Carregando " + String(chunksReceived) + "/" + String(TOTAL_CHUNKS);
  int textWidth = progressText.length() * 6; 
  M5.Display.drawString(progressText, (RESOLUTION - textWidth) / 2, centerY + 50);
  
  // Progress bar
  int barWidth = 80;
  int barHeight = 4;
  int barX = (RESOLUTION - barWidth) / 2;
  int barY = centerY + 65;
  
  M5.Display.drawRect(barX, barY, barWidth, barHeight, WHITE);
  if(chunksReceived > 0) {
    int progressWidth = (barWidth * chunksReceived) / TOTAL_CHUNKS;
    M5.Display.fillRect(barX, barY, progressWidth, barHeight, 0x07E0); // Green
  }
}

int extractChunkIndex(const String& json) {
  int start = json.indexOf("\"chunkIndex\":") + 13;
  int end = json.indexOf(",", start);
  if(end == -1) end = json.indexOf("}", start);
  if(start > 13 && end > start) {
    return json.substring(start, end).toInt();
  }
  return -1;
}

void processChunk(const String& json, int chunkIndex) {
  int dataStart = json.indexOf("\"data\":[") + 8;
  int dataEnd = json.indexOf("]", dataStart);
  
  if(dataStart > 8 && dataEnd > dataStart) {
    String dataStr = json.substring(dataStart, dataEnd);
    
    int bufferOffset = (chunkIndex * CHUNK_SIZE) / 2;
    int byteIndex = 0;
    int startPos = 0;
    
    uint8_t chunkBytes[CHUNK_SIZE];
    
    while(startPos < dataStr.length() && byteIndex < CHUNK_SIZE) {
      int commaPos = dataStr.indexOf(',', startPos);
      if(commaPos == -1) commaPos = dataStr.length();
      
      String valueStr = dataStr.substring(startPos, commaPos);
      chunkBytes[byteIndex] = valueStr.toInt();
      byteIndex++;
      startPos = commaPos + 1;
    }
    
    // Store raw data, it will be corrected later with the inverter
    for(int i = 0; i < byteIndex && (bufferOffset + i/2) < TOTAL_PIXELS; i += 2) {
      if(i + 1 < byteIndex) {
        uint16_t pixel = chunkBytes[i] | (chunkBytes[i+1] << 8);
        imageBuffer[bufferOffset + i/2] = pixel;
      }
    }
  }
}

uint16_t correctColor(uint16_t pixel) {
    return (pixel >> 8) | (pixel << 8);
}

void flipVertical(uint16_t* img, int width, int height) {
  // Troca coluna 0 com coluna (width-1), coluna 1 com coluna (width-2), etc.
  for(int y = 0; y < height; y++) {
    for(int x = 0; x < width / 2; x++) {
      int leftIndex = y * width + x;
      int rightIndex = y * width + (width - 1 - x);
      
      // Swap pixels
      uint16_t temp = img[leftIndex];
      img[leftIndex] = img[rightIndex];
      img[rightIndex] = temp;
    }
  }
}

void handleRoot() {
  String html = R"rawliteral(<!doctype html>
<html>
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>AtomS3 Emoji Display</title>
<style>
  body{
    font-family:Arial,sans-serif;
    background:linear-gradient(135deg,#667eea,#764ba2);
    color:#222;
    margin:0;
    padding:20px;
    min-height:100vh
    }
  .box{
    max-width:900px;
    margin:0 auto;
    background:rgba(255,255,255,0.95);
    padding:30px;
    border-radius:16px;
    box-shadow:0 20px 40px rgba(0,0,0,.15)
    }
  button{
    padding:12px 20px;
    border-radius:8px;
    border:0;
    background:#4b6ef6;
    color:white;
    font-size:16px;
    cursor:pointer;
    margin:5px;
    transition:all 0.3s
    }
  button:hover{
    background:#3b5ef5
    }
  .red-btn{
    background:#ff4757
    } .red-btn:hover{
      background:#ff3838
    }
  .green-btn{
    background:#2ed573
  } .green-btn:hover{
    background:#1dd362
  }
  .blue-btn{
    background:#3742fa
  } .blue-btn:hover{
    background:#2f32e2
  }
  .mode-btn{
    background:#ffa502
  } .mode-btn:hover{
    background:#ff9500
  }
  .emoji-btn{
    background:#5f27cd
  } .emoji-btn:hover{
    background:#4c1fb8
  }
  .delete-btn{
    background:#ff4757
  } .delete-btn:hover{
    background:#ff3838
  }
  #debug{
    font-family:monospace;
    background:#2d3748;
    color:#00ff00;
    padding:15px;
    border-radius:8px;
    margin-top:15px;
    max-height:200px;
    overflow:auto
  }
  .status{
    padding:15px;
    border-radius:8px;
    margin:10px 0;
    font-weight:bold
  }
  .connected{
    background:#d4edda;
    color:#155724
  }
  .disconnected{
    background:#f8d7da;
    color:#721c24
  }
  .progress{
    width:100%;
    height:20px;
    background:#ddd;
    border-radius:10px;
    margin:10px 0
  }
  .progress-bar{
    height:100%;
    background:#4b6ef6;
    border-radius:10px;
    transition:width 0.3s;
    width:0%
  }
  .color-test{
    display:flex;
    justify-content:space-between;
    margin:20px 0
  }
  .color-sample{width:80px;height:80px;border:2px solid #333;border-radius:8px;display:inline-block;margin:5px}
  .mode-selector{background:#f8f9fa;padding:15px;border-radius:8px;margin:15px 0}
</style>
</head>
<body>
<div class="box">
  <h1>🎨 AtomS3 Emoji Display</h1>
  
  <div class="status" id="status">
    <div>WebSocket: <span id="wsStatus">not connected</span></div>
  </div>

  <div class="progress">
    <div class="progress-bar" id="progressBar"></div>
  </div>
  <div id="progressText">Ready to send</div>

  <div style="margin:20px 0">
    <h3>😀 Emoji Display</h3>
    <input id="emojiInput" value="😊" style="font-size:30px;width:100px;text-align:center;padding:8px" maxlength="4"/>
    <button class="emoji-btn" onclick="sendCustomEmoji()">Send Emoji</button>
    <button onclick="previewCanvas()">Preview</button>
    <button class="delete-btn" onclick="deleteLastEmoji()">Delete Last Emoji</button>
  </div>

  <canvas id="canvas" width="128" height="128" style="border:2px solid #ccc;border-radius:8px;background:#000;display:block;margin:15px auto"></canvas>

  <div id="debug"></div>
</div>

<script>
const RESOLUTION = )rawliteral" + String(RESOLUTION) + R"rawliteral(;
const CHUNK_SIZE = )rawliteral" + String(CHUNK_SIZE) + R"rawliteral(;
const TOTAL_CHUNKS = )rawliteral" + String(TOTAL_CHUNKS) + R"rawliteral(;

function logDebug(msg){
  const d = document.getElementById('debug');
  const timestamp = new Date().toLocaleTimeString();
  d.innerHTML = `${timestamp} — ${msg}<br>` + d.innerHTML;
}

function updateProgress(current, total){
  const percent = Math.round((current / total) * 100);
  document.getElementById('progressBar').style.width = percent + '%';
  document.getElementById('progressText').textContent = `Sent ${current}/${total} chunks (${percent}%)`;
}

function testColor(rgb565, colorName) {
  const arr = new Uint16Array(RESOLUTION * RESOLUTION);
  arr.fill(rgb565);
  sendImageInChunks(arr, colorName);
  logDebug(`Testing ${colorName} (0x${rgb565.toString(16).toUpperCase().padStart(4, '0')})`);
}

async function sendImageInChunks(uint16Array, description) {
  if(!ws || ws.readyState !== WebSocket.OPEN) {
    logDebug('WebSocket not connected');
    return;
  }

  logDebug(`Sending ${description} in ${TOTAL_CHUNKS} chunks`);
  
  ws.send(JSON.stringify({
    type: 'image_start',
    description: description,
    totalChunks: TOTAL_CHUNKS,
    resolution: RESOLUTION
  }));

  const buffer = uint16Array.buffer;
  const totalBytes = buffer.byteLength;
  
  for(let i = 0; i < TOTAL_CHUNKS; i++) {
    const start = i * CHUNK_SIZE;
    const end = Math.min(start + CHUNK_SIZE, totalBytes);
    const chunk = buffer.slice(start, end);
    
    const chunkData = {
      type: 'image_chunk',
      chunkIndex: i,
      data: Array.from(new Uint8Array(chunk))
    };
    
    ws.send(JSON.stringify(chunkData));
    updateProgress(i + 1, TOTAL_CHUNKS);
    
    await new Promise(resolve => setTimeout(resolve, 5));
  }
  
  ws.send(JSON.stringify({type: 'image_end'}));
  logDebug(`Finished sending ${description}`);
}

function emojiToRGB565Buffer(emoji){
  const canvas = document.getElementById('canvas');
  const ctx = canvas.getContext('2d');

  canvas.width = RESOLUTION;
  canvas.height = RESOLUTION;

  ctx.fillStyle = '#000000';
  ctx.fillRect(0, 0, RESOLUTION, RESOLUTION);

  const fontSize = Math.floor(RESOLUTION * 0.7);
  ctx.font = `${fontSize}px "Apple Color Emoji", "Segoe UI Emoji", "Noto Color Emoji", Arial`;
  ctx.textAlign = 'center';
  ctx.textBaseline = 'middle';
  ctx.fillText(emoji, RESOLUTION/2, RESOLUTION/2);

  const imageData = ctx.getImageData(0, 0, RESOLUTION, RESOLUTION);
  const pixels = imageData.data;

  const arr = new Uint16Array(RESOLUTION * RESOLUTION);
  for(let i = 0, j = 0; i < pixels.length; i += 4, j++){
    let r = pixels[i];
    let g = pixels[i + 1];
    let b = pixels[i + 2];
    let a = pixels[i + 3];

    if(a < 255){
      const alpha = a / 255.0;
      r = Math.round(r * alpha);
      g = Math.round(g * alpha);
      b = Math.round(b * alpha);
    }

    const r5 = (r >> 3) & 0x1F;
    const g6 = (g >> 2) & 0x3F;
    const b5 = (b >> 3) & 0x1F;
    
    arr[j] = (r5 << 11) | (g6 << 5) | b5;
  }
  
  return arr;
}

let ws = null;

function connectWS(){
  if(ws) { ws.close(); ws = null; }
  
  const proto = (location.protocol === 'https:') ? 'wss://' : 'ws://';
  const host = location.hostname;
  const url = `${proto}${host}:81`;
  
  ws = new WebSocket(url);
  
  document.getElementById('wsStatus').textContent = 'connecting...';
  
  ws.onopen = () => {
    document.getElementById('wsStatus').textContent = 'connected';
    document.getElementById('status').className = 'status connected';
    logDebug(`Connected to ${url}`);
  };
  
  ws.onclose = () => {
    document.getElementById('wsStatus').textContent = 'disconnected';
    document.getElementById('status').className = 'status disconnected';
    logDebug('WebSocket closed');
  };
  
  ws.onerror = () => {
    document.getElementById('wsStatus').textContent = 'error';
    document.getElementById('status').className = 'status disconnected';
    logDebug('WebSocket error');
  };
  
  ws.onmessage = (m) => {
    try {
      const data = JSON.parse(m.data);
      logDebug(`Server: ${data.message || data.type}`);
    } catch(e) {
      logDebug(`Server: ${m.data}`);
    }
  };
}

function sendCustomEmoji(){
  const emoji = document.getElementById('emojiInput').value || '😊';
  const arr = emojiToRGB565Buffer(emoji);
  sendImageInChunks(arr, `EMOJI_${emoji}`);
}

function deleteLastEmoji(){
  if(!ws || ws.readyState !== WebSocket.OPEN) {
    logDebug('WebSocket not connected');
    return;
  }
  
  ws.send(JSON.stringify({
    type: 'delete_emoji'
  }));
  
  logDebug('Delete request sent');
}

function previewCanvas(){
  const emoji = document.getElementById('emojiInput').value || '😊';
  emojiToRGB565Buffer(emoji);
  logDebug('Preview updated');
}

window.addEventListener('load', () => {
  connectWS();
  previewCanvas();
});
</script>
</body>
</html>)rawliteral";

  server.send(200, "text/html", html);
}

void webSocketEvent(uint8_t num, WStype_t type, uint8_t * payload, size_t length) {
  switch(type) {
    case WStype_CONNECTED:
      Serial.printf("Client #%u connected\n", num);
      webSocket.sendTXT(num, "{\"type\":\"connected\",\"message\":\"M5AtomS3 ready for color testing\"}");
      // Doesn't clean screen, keeps the last emoji
      break;
      
    case WStype_DISCONNECTED:
      Serial.printf("Client #%u disconnected\n", num);
      chunksReceived = 0;
      receivingImage = false;
      break;
      
    case WStype_TEXT:
      {
        String message = String((char*)payload);
        Serial.printf("Received: %s\n", message.c_str());
        
        if(message.indexOf("\"type\":\"set_color_mode\"") >= 0) {
          // Extract color mode
          int modePos = message.indexOf("\"mode\":") + 7;
          int modeEnd = message.indexOf(",", modePos);
          if(modeEnd == -1) modeEnd = message.indexOf("}", modePos);
          
          if(modePos > 7 && modeEnd > modePos) {
            colorMode = 1; //message.substring(modePos, modeEnd).toInt();
            Serial.printf("Color mode set to: %d\n", colorMode);
            webSocket.sendTXT(num, "{\"type\":\"mode_set\",\"message\":\"Color mode updated\"}");
          }
          
        } else if(message.indexOf("\"type\":\"delete_emoji\"") >= 0) {
          // delete last emoji, in case you want to keep another one
          deleteEmojiFile();
          M5.Display.fillScreen(BLACK);
          M5.Display.setTextColor(WHITE);
          M5.Display.drawString("Emoji", 40, 50);
          M5.Display.drawString("apagado", 35, 70);
          webSocket.sendTXT(num, "{\"type\":\"emoji_deleted\",\"message\":\"Emoji file deleted\"}");
          
        } else if(message.indexOf("\"type\":\"image_start\"") >= 0) {
          Serial.printf("Starting image reception (mode %d)...\n", colorMode);
          // DON'T DELETE HERE THE FILE - only if a new full emoji comes in
          chunksReceived = 0;
          receivingImage = true;
          memset(imageBuffer, 0, sizeof(imageBuffer));
          M5.Display.fillScreen(0x0010); // Dark blue to show receiving
          webSocket.sendTXT(num, "{\"type\":\"ack\",\"message\":\"Ready for chunks\"}");
          
        } else if(message.indexOf("\"type\":\"image_chunk\"") >= 0) {
          int chunkIndex = extractChunkIndex(message);
          if(chunkIndex >= 0 && chunkIndex < TOTAL_CHUNKS) {
            processChunk(message, chunkIndex);
            chunksReceived++;
            if(chunksReceived % 2 == 0) { // Show progress every 2 chunks
              Serial.printf("Chunk %d/%d\n", chunksReceived, TOTAL_CHUNKS);
            }
          }
          
        } else if(message.indexOf("\"type\":\"image_end\"") >= 0) {
          Serial.printf("Image complete! Mode %d, %d chunks\n", colorMode, chunksReceived);
          if(receivingImage) {
            // Saves raw chunks before correction
            saveEmojiChunks(imageBuffer);
            
            // Apply color correction and display
            for(int i = 0; i < TOTAL_PIXELS; i++) {
              imageBuffer[i] = correctColor(imageBuffer[i]);
            }
            // Flips image vertically (left-to-right and vice-versa)
            flipVertical(imageBuffer, RESOLUTION, RESOLUTION);
            M5.Display.pushImage(0, 0, RESOLUTION, RESOLUTION, imageBuffer);
            Serial.printf("Image displayed with color mode %d\n", colorMode);
            webSocket.sendTXT(num, "{\"type\":\"complete\",\"message\":\"Image displayed and saved\"}");
          }
          receivingImage = false;
          chunksReceived = 0;
        }
      }
      break;
      
    default:
      break;
  }
}

void setup() {
  M5.begin();
  Serial.begin(115200);
  delay(100);
  
  Serial.println("\n=== M5AtomS3 Emoji Display ===");
  
  // Initializes SPIFFS for file management
  if (!SPIFFS.begin(true)) {
    Serial.println("Erro ao inicializar SPIFFS");
    return;
  }
  Serial.println("SPIFFS inicializado com sucesso");
  
  M5.Display.setRotation(0);
  M5.Display.setBrightness(150);
  
  M5.Display.setTextColor(WHITE);
  M5.Display.drawString("WiFi...", 10, 10);
  
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);
  Serial.print("Connecting to WiFi");
  
  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED && attempts < 30) {
    delay(500);
    Serial.print(".");
    attempts++;
  }
  
  if (WiFi.status() == WL_CONNECTED) {
    Serial.printf("\nWiFi connected! IP: %s\n", WiFi.localIP().toString().c_str());
    
    // Shows connection info temporarily, showing last emoji after a few seconds
    M5.Display.fillScreen(GREEN);
    M5.Display.setTextColor(BLACK);
    M5.Display.drawString("Connected!", 30, 50);
    M5.Display.drawString(WiFi.localIP().toString(), 5, 70);
    delay(3000);
    
    // Exhibits last saved emoji
    displayLastEmoji();
  }
  
  server.on("/", handleRoot);
  server.begin();
  
  webSocket.begin();
  webSocket.onEvent(webSocketEvent);
  
  Serial.printf("Open: http://%s:3000\n", WiFi.localIP().toString().c_str());
}

void loop() {
  server.handleClient();
  webSocket.loop();
  if(receivingImage){
    waitingAnimation();
    animationFrame++;
  }
    
  M5.update();
  
  //to give the esp32 a rest
  delay(1);
}