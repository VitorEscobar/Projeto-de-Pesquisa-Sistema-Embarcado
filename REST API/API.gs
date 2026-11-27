const SPREADSHEET_ID = "SEU_ID";

// Função para lidar com requisições GET (Leitura de dados)
function doGet(e) {
  try {
    const spreadsheet = SpreadsheetApp.openById(SPREADSHEET_ID);
    const sheet = spreadsheet.getSheets()[0]; 
    
    const rows = sheet.getDataRange().getValues();
    const headers = rows.shift();
    
    // Converte as linhas em um array de objetos JSON
    const data = rows.map(row => {
      let obj = {};
      headers.forEach((header, index) => {
        obj[header] = row[index];
      });
      return obj;
    });
    
    return ContentService.createTextOutput(JSON.stringify({ status: "success", data: data }))
      .setMimeType(ContentService.MimeType.JSON);
      
  } catch (error) {
    return ContentService.createTextOutput(JSON.stringify({ status: "error", message: error.toString() }))
      .setMimeType(ContentService.MimeType.JSON);
  }
}

// Função para lidar com requisições POST
function doPost(e) {
  try {
    const spreadsheet = SpreadsheetApp.openById(SPREADSHEET_ID);
    const sheet = spreadsheet.getSheets()[0];
    
    const requestData = JSON.parse(e.postData.contents);
    
    // Exemplo: espera um objeto JSON com uma propriedade "values" (array)
    // Ex: { "values": ["João", 25, "joao@email.com"] }
    if (requestData.values) {
      sheet.appendRow(requestData.values);
    }
    
    return ContentService.createTextOutput(JSON.stringify({ status: "success", message: "Dado inserido com sucesso!" }))
      .setMimeType(ContentService.MimeType.JSON);
      
  } catch (error) {
    return ContentService.createTextOutput(JSON.stringify({ status: "error", message: error.toString() }))
      .setMimeType(ContentService.MimeType.JSON);
  }
}

